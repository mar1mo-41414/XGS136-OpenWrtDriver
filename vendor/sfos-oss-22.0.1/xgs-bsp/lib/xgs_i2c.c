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
#include <semaphore.h>
#include <errno.h>
#include <string.h>

#include "xgs_cpld.h"
#include "xgs_eeprom.h"
#include "xgs_platform_internal.h"

#define CPLD_I2C_RESOURCE "/cpld.i2c"

struct xgs_i2c_handle {
	int bus;
	sem_t *sem_i2c;
	int local_bus;
	char cpld_name;
	struct xgs_cpld_handle *xch;
	struct xgs_eeprom_handle *xeh;
};

static int xgs_i2c_cpld_write8(struct xgs_i2c_handle *xih, uint8_t addr, uint8_t reg, uint8_t val);
static int xgs_i2c_cpld_read8(struct xgs_i2c_handle *xih, uint8_t addr, uint8_t reg, uint8_t *val);

void xgs_i2c_close(struct xgs_i2c_handle *xih)
{
	if (xih) {
		if (xih->sem_i2c && xih->sem_i2c != SEM_FAILED)
			sem_close(xih->sem_i2c);
		if (xih->xeh)
			xgs_eeprom_close(xih->xeh);
		if (xih->xch)
			xgs_cpld_close(xih->xch);
		free(xih);
	}
}

struct xgs_i2c_handle *xgs_i2c_open(int bus)
{
	int serrno;
	struct xgs_i2c_handle *xih = NULL;

	if (bus < 0) {
		errno = EINVAL;
		goto error_exit;
	}
	xih = calloc(1, sizeof(struct xgs_i2c_handle));
	if (!xih)
		goto error_exit;
	xih->bus = bus;
	xih->sem_i2c = sem_open(CPLD_I2C_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xih->sem_i2c == SEM_FAILED)
		goto error_exit;
	if (bus >= 0 && bus < 16) {
		xih->xeh = xgs_eeprom_open(bus, 8, 0);
		if (xih->xeh)
			goto exit;
		goto error_exit;
	}
	xih->cpld_name = 1;
	if (bus >= 16 && bus < 32) {
		xih->cpld_name = 0;
		xih->local_bus = bus - 16;
	}
	if (bus >= 32 && bus < 48) {
		xih->cpld_name = 'A';
		xih->local_bus = bus - 32;
	}
	if (bus >= 48 && bus < 64) {
		xih->cpld_name = 'B';
		xih->local_bus = bus - 48;
	}
	if (xih->cpld_name == 1) {
		errno = EINVAL;
		goto error_exit;
	}
	xih->xch = xgs_cpld_open();
	if (!xih->xch)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	xgs_i2c_close(xih);
	xih = NULL;
	errno = serrno;
exit:
	return xih;
}

int xgs_i2c_read(struct xgs_i2c_handle *xih, uint8_t busaddr, uint8_t reg, uint8_t *data)
{
	int rc = 0;

	if (!xih || busaddr > 0x7f) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xih->bus >= 0 && xih->bus < 16) {
		rc = xgs_eeprom_smbus_set_busaddr(xih->xeh, busaddr);
		if (rc < 0)
			goto exit;
		rc = xgs_eeprom_smbus_read(xih->xeh, reg, data);
		goto exit;
	}
	rc = xgs_i2c_cpld_read8(xih, busaddr, reg, data);
exit:
	return rc;
}

int xgs_i2c_write(struct xgs_i2c_handle *xih, uint8_t busaddr, uint8_t reg, uint8_t data)
{
	int rc = 0;

	if (!xih || busaddr > 0x7f) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xih->bus >= 0 && xih->bus < 16) {
		rc = xgs_eeprom_smbus_set_busaddr(xih->xeh, busaddr);
		if (rc < 0)
			goto exit;
		rc = xgs_eeprom_smbus_write(xih->xeh, reg, data);
		goto exit;
	}
	rc = xgs_i2c_cpld_write8(xih, busaddr, reg, data);
exit:
	return rc;
}

#define CPLD_I2C_DATA (0x00031)
#define CPLD_I2C_CNTL (0x00030)
#define CPLD_I2C_CNTL_MUX(x) (((x) & 0xf) << 28)
#define CPLD_I2C_CNTL_STATUS_of(x) (((x) >> 26) & 3)
#define CPLD_I2C_CNTL_STATUS_READY (0)
#define CPLD_I2C_CNTL_STATUS_COMPL (1)
#define CPLD_I2C_CNTL_STATUS_ERROR (2)
#define CPLD_I2C_CNTL_STATUS_BUSY  (3)
#define CPLD_I2C_CNTL_S(x) (((x) & 1) << 16)
#define CPLD_I2C_CNTL_S_16 (1)
#define CPLD_I2C_CNTL_S_8 (0)
#define CPLD_I2C_CNTL_ADDR(x) (((x) & 0x7f) << 9)
#define CPLD_I2C_CNTL_OP(x) (((x) & 1) << 8)
#define CPLD_I2C_CNTL_OP_READ (1)
#define CPLD_I2C_CNTL_OP_WRITE (0)
#define CPLD_I2C_CNTL_REG(x) ((x) & 0xff)
#define CPLD_I2C_RESET (0x00008)
#define CPLD_I2C_RESET_BIT BIT(24)
#define CPLD_I2C_TIMEOUT (1000)

#define CPLD_I2C_M_DATA (0x1d)
#define CPLD_I2C_M_CNTL (0x1e)
#define CPLD_I2C_M_CNTL_STATUS_of(x) (((x) >> 10) & 3)
#define CPLD_I2C_M_ADDR (0x1c)

static int cpld_i2c_busy_wait_spi(struct xgs_i2c_handle *xih)
{
	uint64_t us = xgs_tickcount_us();
	uint32_t val;
	int rc;
	int min_loop = 20;

	for ( ;; ) {
		rc = xgs_cpld_read(xih->xch, xih->cpld_name, CPLD_I2C_CNTL, &val);
		if (rc != 0)
			return rc;
		if (CPLD_I2C_CNTL_STATUS_of(val) != CPLD_I2C_CNTL_STATUS_BUSY)
			break;

		if ((xgs_tickcount_us() - us) > 100 * 1000 && min_loop < 0) {
			fprintf(stderr, "%s() timed out\n", __func__);
			return XGS_ERRNO(EBUSY);
		}
		min_loop--;
	}
	return 0;
}

static int cpld_i2c_busy_wait_mdio(struct xgs_i2c_handle *xih)
{
	uint64_t us = xgs_tickcount_us();
	uint32_t val;
	int rc;
	int min_loop = 20;

	for ( ;; ) {
		rc = xgs_cpld_read(xih->xch, xih->cpld_name, CPLD_I2C_M_CNTL, &val);
		if (rc != 0)
			return rc;
		if (CPLD_I2C_M_CNTL_STATUS_of(val) != CPLD_I2C_CNTL_STATUS_BUSY)
			break;

		if ((xgs_tickcount_us() - us) > 100 * 1000 && min_loop < 0) {
			fprintf(stderr, "%s() timed out\n", __func__);
			return XGS_ERRNO(EBUSY);
		}
		min_loop--;
	}
	return 0;
}

static int i2c_cpld_transact_mdio(struct xgs_i2c_handle *xih, uint32_t control, uint32_t *data, int read)
{
	int rc;

	rc = cpld_i2c_busy_wait_mdio(xih);
	if (rc)
		goto exit;
	if (!read) {
		rc = xgs_cpld_write(xih->xch, xih->cpld_name, CPLD_I2C_M_DATA, *data & 0xffff);
		if (rc != 0)
			goto exit;
	}
	rc = xgs_cpld_write(xih->xch, xih->cpld_name, CPLD_I2C_M_CNTL, (control >> 16) & 0xffff);
	if (rc != 0)
		goto exit;
	rc = xgs_cpld_write(xih->xch, xih->cpld_name, CPLD_I2C_M_ADDR, control & 0xffff);
	if (rc != 0)
		goto exit;
	rc = cpld_i2c_busy_wait_mdio(xih);
	if (rc)
		goto exit;
	if (read) {
		rc = xgs_cpld_read(xih->xch, xih->cpld_name, CPLD_I2C_M_DATA, data);
		if (rc != 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int i2c_cpld_transact_spi(struct xgs_i2c_handle *xih, uint32_t control, uint32_t *data, int read)
{
	int rc;

	rc = cpld_i2c_busy_wait_spi(xih);
	if (rc)
		goto exit;
	if (!read) {
		rc = xgs_cpld_write(xih->xch, xih->cpld_name, CPLD_I2C_DATA, *data);
		if (rc != 0)
			goto exit;
	}
	rc = xgs_cpld_write(xih->xch, xih->cpld_name, CPLD_I2C_CNTL, control);
	if (rc != 0)
		goto exit;
	rc = cpld_i2c_busy_wait_spi(xih);
	if (rc)
		goto exit;
	if (read) {
		rc = xgs_cpld_read(xih->xch, xih->cpld_name, CPLD_I2C_DATA, data);
		if (rc != 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int i2c_cpld_transact(struct xgs_i2c_handle *xih, uint32_t control, uint32_t *data, int read)
{
	int rc;
	int serrno;

	rc = sem_wait(xih->sem_i2c);
	if (rc)
		return rc;

	if (xih->cpld_name) {
		rc = i2c_cpld_transact_mdio(xih, control, data, read);
		if (rc)
			goto exit;
	} else {
		rc = i2c_cpld_transact_spi(xih, control, data, read);
		if (rc)
			goto exit;
	}
	rc = 0;
exit:
	serrno = errno;
	sem_post(xih->sem_i2c);
	errno = serrno;

	return rc;
}

static int xgs_i2c_cpld_read8(struct xgs_i2c_handle *xih, uint8_t addr, uint8_t reg, uint8_t *val)
{
	int rc;
	uint32_t data;
	uint32_t control;

	control = CPLD_I2C_CNTL_MUX(xih->local_bus) |
		CPLD_I2C_CNTL_S(CPLD_I2C_CNTL_S_8) |
		CPLD_I2C_CNTL_ADDR(addr) |
		CPLD_I2C_CNTL_OP(CPLD_I2C_CNTL_OP_READ) |
		CPLD_I2C_CNTL_REG(reg);

	rc = i2c_cpld_transact(xih, control, &data, 1);
	if (rc)
		return rc;

	*val = data & 0xff;

	return 0;
}

static int xgs_i2c_cpld_write8(struct xgs_i2c_handle *xih, uint8_t addr, uint8_t reg, uint8_t val)
{
	uint32_t data;
	uint32_t control;

	control = CPLD_I2C_CNTL_MUX(xih->local_bus) |
		CPLD_I2C_CNTL_S(CPLD_I2C_CNTL_S_8) |
		CPLD_I2C_CNTL_ADDR(addr) |
		CPLD_I2C_CNTL_OP(CPLD_I2C_CNTL_OP_WRITE) |
		CPLD_I2C_CNTL_REG(reg);
	data = val;

	return i2c_cpld_transact(xih, control, &data, 0);
}

int xgs_i2c_prom_test(struct xgs_i2c_handle *xih, int count, uint8_t busaddr, uint8_t regstart, int size)
{
	int rc = 0;
	int i;
	int j;
	uint8_t buf[256];
	uint8_t test_byte;
	int not_all_same = 0;

	if (!xih || busaddr > 0x7f ||
	    size < 1 || (regstart + size) > 256) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	memset(buf, 0, sizeof(buf));
	for (i = regstart; i < (regstart + size); i++) {
		rc = xgs_i2c_read(xih, busaddr, i & 0xff, &buf[i]);
			if (rc < 0)
				goto exit;
	}
	test_byte = buf[regstart];
	for (i = regstart; i < (regstart + size); i++) {
		if (test_byte != buf[i])
			not_all_same = 1;
	}
	if (!not_all_same) {
		fprintf(stderr, "Entire test range is same value of 0x%2.2x\n", test_byte);
		rc = -1;
		goto exit;
	}
	for (j = 0; j < count; j++)
		for (i = regstart; i < (regstart + size); i++) {
			rc = xgs_i2c_read(xih, busaddr, i & 0xff, &test_byte);
				if (rc < 0)
					goto exit;
			if (test_byte != buf[i]) {
				fprintf(stderr, "Data mismatch. First read 0x%2.2x %d read 0x%2.2x\n", buf[i], j + 1, test_byte);
				rc = -1;
				goto exit;
			}
		}
exit:
	return rc;
}

int xgs_i2c_scratch_test(struct xgs_i2c_handle *xih, int count, uint8_t busaddr, uint8_t reg, uint8_t mask)
{
	int rc = 0;
	int i;
	uint8_t val = 0;

	if (!xih || busaddr > 0x7f) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	for (i = 0; i < count; i++) {
		rc = xgs_i2c_write(xih, busaddr, reg, i & 0xff);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_i2c_write %s\n", strerror(errno));
			goto exit;
		}
		rc = xgs_i2c_read(xih, busaddr, reg, &val);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_i2c_write %s\n", strerror(errno));
			goto exit;
		}
		if ((val & mask) != (i & mask)) {
			fprintf(stderr, "Error data read 0x%2.2x doesn't match data written 0x%2.2x\n", val & mask, i & mask);
			rc = -1;
			goto exit;
		}
	}
exit:
	return rc;
}
