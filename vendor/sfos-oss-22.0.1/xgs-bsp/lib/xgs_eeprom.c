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
#include <linux/i2c.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <gpiod.h>

#include "xgs_platform.h"
#include "xgs_eeprom.h"
#include "xgs_mdio_internal.h"

struct xgs_eeprom_handle {
	int fd;
	int addr_bytes;
	uint8_t busaddr;
	int gpio_chip;
	int gpio_pin;
	int gpio_value;
	uint32_t funcs;
	int bus;
#ifdef __x86_64__
	struct xgs_ies_i2c_handle *xiih;
#endif
};

static int pin_set_gpio(int invert, int gpio_chip, int gpio_pin, int val)
{
	int rc = 0;
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line = NULL;
	int defval;

	if (gpio_chip < 0)
		goto exit;
	invert &= 1;
	defval = (val & 1) ^ invert;
	chip = gpiod_chip_open_by_number(gpio_chip);
	if (!chip) {
		rc = -1;
		goto exit;
	}
	line = gpiod_chip_get_line(chip, gpio_pin);
	if (!line) {
		rc = -1;
		goto exit;
	}
	rc = gpiod_line_request_output(line, "xgs_pin", defval);
	if (rc < 0)
		goto exit;
	rc = 0;

exit:
	if (line)
		gpiod_line_release(line);
	if (chip)
		gpiod_chip_close(chip);

	return rc;
}

struct xgs_eeprom_handle *xgs_eeprom_open(int bus, int addr_width, uint8_t busaddr)
{
	int serrno;
	int rc;
	char i2c_bus[40];
	struct xgs_eeprom_handle *xih = NULL;

	if (bus < 0 || bus > 15 || (addr_width != 8 && addr_width != 16)) {
		errno = EINVAL;
		goto error_exit;
	}
	snprintf(i2c_bus, sizeof(i2c_bus), "/dev/i2c-%d", bus);
	xih = calloc(1, sizeof(struct xgs_eeprom_handle));
	if (!xih)
		goto error_exit;
	xih->bus = bus;
	xih->busaddr = busaddr;
	xih->gpio_chip = -1;
	if (addr_width == 8)
		xih->addr_bytes = 1;
	else
		xih->addr_bytes = 2;
#ifdef __x86_64__
	if (bus >= 10 && bus <= 15 && addr_width != 8)
		goto error_exit;
	if (bus >= 10 && bus <= 15) {
		xih->xiih = xgs_ies_i2c_open(bus);
		if (!xih->xiih)
			goto error_exit;
		goto exit;
	}
#endif
	xih->fd = open(i2c_bus, O_RDWR);
	if (xih->fd < 0)
		goto error_exit;
	rc = ioctl(xih->fd, I2C_FUNCS, &xih->funcs);
	if (rc < 0)
		goto error_exit;

	goto exit;

error_exit:
	serrno = errno;
	if (xih) {
#ifdef __x86_64__
		if (xih->xiih)
			xgs_ies_i2c_close(xih->xiih);
#endif
		if (xih->fd > -1)
			close(xih->fd);
		free(xih);
		xih = NULL;
		errno = serrno;
	}
exit:
	return xih;
}

void xgs_eeprom_close(struct xgs_eeprom_handle *xih)
{
	if (xih) {
#ifdef __x86_64__
		if (xih->xiih)
			xgs_ies_i2c_close(xih->xiih);
#endif
		if (xih->fd > -1)
			close(xih->fd);
		free(xih);
	}
}

static int eeprom_smbus_read_raw(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t *data)
{
	int rc = 0;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

#ifdef __x86_64__
	if (xih->bus >= 10 && xih->bus <= 15) {
		rc = xgs_ies_i2c_read(xih->xiih, xih->busaddr, reg, data);
		goto exit;
	}
#endif

	memset(&args, 0, sizeof(args));
	args.read_write = I2C_SMBUS_READ;
	args.command = reg;
	args.size = I2C_SMBUS_BYTE_DATA;
	args.data = &smb_data;
	rc = ioctl(xih->fd, I2C_SMBUS, &args);
	if (rc < 0)
		goto exit;
	*data = smb_data.byte & 0xff;

exit:
	return rc;
}

static int eeprom_smbus_write_raw(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t data)
{
	int rc = 0;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

#ifdef __x86_64__
	if (xih->bus >= 10 && xih->bus <= 15) {
		rc = xgs_ies_i2c_write(xih->xiih, xih->busaddr, reg, data);
		goto exit;
	}
#endif

	memset(&args, 0, sizeof(args));
	args.read_write = I2C_SMBUS_WRITE;
	args.command = reg;
	args.size = I2C_SMBUS_BYTE_DATA;
	args.data = &smb_data;
	smb_data.byte = data;
	rc = ioctl(xih->fd, I2C_SMBUS, &args);
	if (rc < 0)
		goto exit;

exit:
	return rc;
}

int xgs_eeprom_read(struct xgs_eeprom_handle *xih, uint8_t *buf, int offset, int length)
{
	int rc = 0;
	int p;
	unsigned char addr[2];

	if (!xih || !buf ||
	    length < 0 || length > XGS_EEPROM_MAX_PAGE ||
	    offset < 0 || offset > 0xffff) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	if (xih->addr_bytes == 1) {
		addr[0] = offset & 0xff;
	} else {
		addr[0] = (offset >> 8) & 0xff;
		addr[1] = offset & 0xff;
	}

	rc = flock(xih->fd, LOCK_EX);
	if (rc == -1)
		goto exit;
	rc = ioctl(xih->fd, I2C_SLAVE, xih->busaddr);
	if (rc < 0)
		goto exit;
	if (xih->funcs & I2C_FUNC_I2C) {
		rc = write(xih->fd, addr, xih->addr_bytes);
		if (rc != xih->addr_bytes) {
			rc = -1;
			goto exit;
		}
		rc = read(xih->fd, buf, length);
		if (rc != length) {
			rc = -1;
			goto exit;
		}
	} else if (xih->funcs & I2C_FUNC_SMBUS_READ_BYTE) {
		p = offset;
		while (length > 0) {
			rc = eeprom_smbus_read_raw(xih, p, buf);
			if (rc < 0)
				goto exit;
			p++;
			length--;
			buf++;
		}
	} else {
		rc = -1;
		errno = ENOTSUP;
		goto exit;
	}

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_write(struct xgs_eeprom_handle *xih, uint8_t *buf, int offset, int length)
{
	int rc = 0;
	int p;
	unsigned char buffer[258];

	if (!xih || !buf ||
	    length < 0 || length > XGS_EEPROM_MAX_PAGE ||
	    offset < 0 || offset > 0xffff) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	if (xih->addr_bytes == 1) {
		buffer[0] = offset & 0xff;
	} else {
		buffer[0] = (offset >> 8) & 0xff;
		buffer[1] = offset & 0xff;
	}
	memcpy(buffer + xih->addr_bytes, buf, length);

	rc = flock(xih->fd, LOCK_EX);
	if (rc == -1)
		goto exit;
	rc = ioctl(xih->fd, I2C_SLAVE, xih->busaddr);
	if (rc < 0)
		goto exit;

	if (xih->funcs & I2C_FUNC_I2C) {
		rc = write(xih->fd, buffer, xih->addr_bytes + length);
		if (rc != (xih->addr_bytes + length)) {
			rc = -1;
			goto exit;
		}
	} else if (xih->funcs & I2C_FUNC_SMBUS_WRITE_BYTE) {
		p = offset;
		while (length > 0) {
			rc = eeprom_smbus_write_raw(xih, p, *buf);
			if (rc < 0)
				goto exit;
			p++;
			length--;
			buf++;
		}
	} else {
		rc = -1;
		errno = ENOTSUP;
		goto exit;
	}

exit:
	if (xih)
		flock(xih->fd, LOCK_UN);

	return rc;
}

static int setup_smbus(struct xgs_eeprom_handle *xih)
{
	int rc = 0;

#ifdef __x86_64__
	if (xih->bus >= 10 && xih->bus <= 15)
		goto exit;
#endif
	rc = flock(xih->fd, LOCK_EX);
	if (rc == -1)
		goto exit;
	rc = pin_set_gpio(0, xih->gpio_chip, xih->gpio_pin, xih->gpio_value);
	if (rc < 0)
		goto exit;
	rc = ioctl(xih->fd, I2C_SLAVE, xih->busaddr);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_eeprom_smbus_read(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t *data)
{
	int rc = 0;

	if (!xih || xih->addr_bytes != 1 || !data) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	rc = eeprom_smbus_read_raw(xih, reg, data);

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_write(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t data)
{
	int rc = 0;

	if (!xih || xih->addr_bytes != 1) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	rc = eeprom_smbus_write_raw(xih, reg, data);

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_send(struct xgs_eeprom_handle *xih, uint8_t reg)
{
	int rc = 0;
	struct i2c_smbus_ioctl_data args;

	if (!xih || xih->addr_bytes != 1) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	memset(&args, 0, sizeof(args));
	args.read_write = I2C_SMBUS_WRITE;
	args.command = reg;
	args.size = I2C_SMBUS_BYTE;
	args.data = NULL;
	rc = ioctl(xih->fd, I2C_SMBUS, &args);
	if (rc < 0)
		goto exit;

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_set_busaddr(struct xgs_eeprom_handle *xeh, uint8_t busaddr)
{
	if (!xeh || busaddr > 0x7f) {
		errno = EINVAL;
		return -1;
	}
	xeh->busaddr = busaddr;
	return 0;
}

int xgs_eeprom_smbus_read_word(struct xgs_eeprom_handle *xih, uint8_t reg, uint16_t *data)
{
	int rc = 0;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

	if (!xih || xih->addr_bytes != 1 || !data) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	memset(&args, 0, sizeof(args));
	args.read_write = I2C_SMBUS_READ;
	args.command = reg;
	args.size = I2C_SMBUS_WORD_DATA;
	args.data = &smb_data;
	rc = ioctl(xih->fd, I2C_SMBUS, &args);
	if (rc < 0)
		goto exit;
	*data = smb_data.word & 0xffff;

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_read_block(struct xgs_eeprom_handle *xih, uint8_t reg, uint8_t *data, int len)
{
	int rc = 0;
	int i;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

	if (!xih || xih->addr_bytes != 1 || !data ||
	    len < 1 || len > I2C_SMBUS_BLOCK_MAX) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	memset(&args, 0, sizeof(args));
	memset(&smb_data, 0, sizeof(smb_data));
	args.read_write = I2C_SMBUS_READ;
	args.command = reg;
	args.size = I2C_SMBUS_BLOCK_DATA;
	args.data = &smb_data;
	smb_data.block[0] = len;
	rc = ioctl(xih->fd, I2C_SMBUS, &args);
	if (rc < 0)
		goto exit;
	for (i = 0; i < len; i++)
		data[i] = smb_data.block[i + 1];

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_read_i2c_select(struct xgs_eeprom_handle *xih, struct xgs_plt_handle *xph, int slot_name)
{
	int rc = 0;
	int count;
	const char *i2c;
	char key[128];

	if (!slot_name)
		goto exit;
	snprintf(key, sizeof(key), "slot%c.i2c_select", slot_name);
	i2c = xgs_plt_me_get(xph, key);
	if (i2c) {
		count = sscanf(i2c, "gpio:%i:%i:%i", &xih->gpio_chip, &xih->gpio_pin, &xih->gpio_value);
		if (count != 3) {
			rc = -1;
			goto exit;
		}
	}
exit:
	return rc;
}

int xgs_eeprom_smbus_read4(struct xgs_eeprom_handle *xih, uint8_t reg, uint32_t *data)
{
	int rc = 0;
	int i;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

	if (!xih || xih->addr_bytes != 1 || !data) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	*data = 0;
	for (i = 0; i < 4; i++) {
		memset(&args, 0, sizeof(args));
		args.read_write = I2C_SMBUS_READ;
		args.command = (reg << 2) + i;
		args.size = I2C_SMBUS_BYTE_DATA;
		args.data = &smb_data;
		rc = ioctl(xih->fd, I2C_SMBUS, &args);
		if (rc < 0)
			goto exit;
		*data |= (smb_data.byte & 0xff) << (i << 3);
	}

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}

int xgs_eeprom_smbus_write4(struct xgs_eeprom_handle *xih, uint8_t reg, uint32_t data)
{
	int rc = 0;
	int i;
	struct i2c_smbus_ioctl_data args;
	union i2c_smbus_data smb_data;

	if (!xih || xih->addr_bytes != 1) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = setup_smbus(xih);
	if (rc < 0)
		goto exit;

	for (i = 0; i < 4; i++) {
		memset(&args, 0, sizeof(args));
		args.read_write = I2C_SMBUS_WRITE;
		args.command = (reg << 2) + i;
		args.size = I2C_SMBUS_BYTE_DATA;
		args.data = &smb_data;
		smb_data.byte = (data >> (i << 3)) & 0xff;
		rc = ioctl(xih->fd, I2C_SMBUS, &args);
		if (rc < 0)
			goto exit;
	}

exit:
	if (xih && xih->fd >= 0)
		flock(xih->fd, LOCK_UN);

	return rc;
}
