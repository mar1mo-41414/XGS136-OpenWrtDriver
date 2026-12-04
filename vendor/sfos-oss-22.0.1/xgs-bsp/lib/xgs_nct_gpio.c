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

#include "xgs_platform_internal.h"
#include "xgs_platform.h"
#include "xgs_nct_gpio.h"

#define NCT_RESOURCE "/xgs-nct-gpio"

struct xgs_nct_handle {
	sem_t *sem_nct;
};

#define NCTGPIO     (0xa00)
#define NCTGPIO_GSR (NCTGPIO)
#define NCTGPIO_IOR (NCTGPIO + 1)
#define NCTGPIO_DAT (NCTGPIO + 2)
#define NCTGPIO_INV (NCTGPIO + 3)
#define NCTGPIO_DST (NCTGPIO + 4)

#define NCTIA    (0x002e)
#define NCTIAI   (NCTIA)
#define NCTIAD   (NCTIA + 1)

struct xgs_nct_handle *xgs_nct_open(void)
{
	int serrno;
	int rc;
	struct xgs_nct_handle *xnh = NULL;

	xnh = calloc(1, sizeof(struct xgs_nct_handle));
	if (!xnh)
		goto error_exit;
	rc = ioperm(NCTGPIO, 8, 1);
	if (rc < 0)
		goto error_exit;
	rc = ioperm(NCTIA, 2, 1);
	if (rc < 0)
		goto error_exit;
	xnh->sem_nct = sem_open(NCT_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xnh->sem_nct == SEM_FAILED)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	if (xnh) {
		free(xnh);
		xnh = NULL;
		errno = serrno;
	}
exit:
	return xnh;
}

void xgs_nct_close(struct xgs_nct_handle *xnh)
{
	ioperm(NCTGPIO, 8, 0);
	ioperm(NCTIA, 2, 0);
	if (xnh->sem_nct && xnh->sem_nct != SEM_FAILED)
		sem_close(xnh->sem_nct);
	if (xnh)
		free(xnh);
}

static uint8_t nct_ia_readb(uint8_t reg)
{
	outb(reg, NCTIAI);
	return inb(NCTIAD);
}

static void nct_ia_writeb(uint8_t reg, uint8_t data)
{
	outb(reg, NCTIAI);
	outb(data, NCTIAD);
}

static void nct_ia_start(void)
{
	outb(0x87, NCTIAI);
	outb(0x87, NCTIAI);
}

static void nct_ia_stop(void)
{
	outb(0xaa, NCTIAI);
}

int xgs_nct_ia_readb(struct xgs_nct_handle *xnh, uint8_t dev, uint8_t reg, uint8_t *data)
{
	int rc = 0;

	rc = sem_wait(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	nct_ia_start();
	nct_ia_writeb(0x07, dev);
	*data = nct_ia_readb(reg);
	nct_ia_stop();
	sem_post(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_nct_ia_writeb(struct xgs_nct_handle *xnh, uint8_t dev, uint8_t reg, uint8_t data)
{
	int rc = 0;

	rc = sem_wait(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	nct_ia_start();
	nct_ia_writeb(0x07, dev);
	nct_ia_writeb(reg, data);
	nct_ia_stop();
	sem_post(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_nct_pin_set(struct xgs_nct_handle *xnh, uint8_t pin, int data)
{
	int rc = 0;
	uint8_t value;

	if (pin > 7) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = sem_wait(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	outb(0, NCTGPIO_GSR);
	value = inb(NCTGPIO_DAT);
	value &= ~BIT(pin);
	if (data)
		value |= BIT(pin);
	outb(value, NCTGPIO_DAT);
	sem_post(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_nct_pin_get(struct xgs_nct_handle *xnh, uint8_t pin, int *data)
{
	int rc = 0;
	uint8_t value;

	if (pin > 7) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = sem_wait(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	outb(0, NCTGPIO_GSR);
	value = inb(NCTGPIO_DAT);
	value &= BIT(pin);
	*data = 0;
	if (value)
		*data = 1;
	sem_post(xnh->sem_nct);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
