/*
 * Copyright 2019 Sophos
 *
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>

#include <xgs_platform.h>
#include "xgs_platform_internal.h"
#include <xgs_poe.h>
#include <xgs_eeprom.h>

struct xgs_poe_handle {
	struct xgs_plt_handle *xph;
	struct xgs_eeprom_handle *xeh;
	int i2c_bus;
	int simple;
	const char **ports;
	int port_count;
	uint16_t *poe_mod_ids;
	int poe_module_count;
};

struct xgs_poe_i2c_info {
	int bus;
	uint8_t dev;
	int poe_module_port;
};

static int _xgs_poe_port_get_power_status(struct xgs_poe_handle *xpoeh,
					  struct xgs_poe_i2c_info *i2c_info, uint8_t *power_enabled,
					  uint8_t *power_good);

struct xgs_poe_handle *xgs_poe_open(void)
{
	int serrno;
	struct xgs_poe_handle *xpoeh;

	xpoeh = calloc(1, sizeof(struct xgs_poe_handle));
	if (!xpoeh)
		goto error_exit;
	xpoeh->xph = xgs_plt_open(O_RDONLY);
	if (!xpoeh->xph)
		goto error_exit;

	goto exit;
error_exit:
	serrno = errno;
	if (xpoeh) {
		if (xpoeh->xeh)
			xgs_eeprom_close(xpoeh->xeh);
		if (xpoeh->xph)
			xgs_plt_close(xpoeh->xph);
		free(xpoeh);
		xpoeh = NULL;
		errno = serrno;
	}
exit:
	return xpoeh;
}

void xgs_poe_close(struct xgs_poe_handle *xpoeh)
{
	if (xpoeh) {
		if (xpoeh->xeh)
			xgs_eeprom_close(xpoeh->xeh);
		if (xpoeh->xph)
			xgs_plt_close(xpoeh->xph);
		free(xpoeh);
	}
}

#define MAX_PORT_COUNT                          128
#define MAX_MODULE_COUNT                        16
#define XGS_POE_NFP_ID_FROM_MOD_ID(m)           (((m) >> 8) & 0xff)
#define XGS_POE_BUS_ID_FROM_MOD_ID(m)           ((m) & 0xff)
#define XGS_POE_MOD_ID_FROM_NFP_ID_BUS_ID(n, b) (((n) << 8) | ((b) & 0xff))

#define XGS_POE_REG_DETEVN			0x4
#define XGS_POE_REG_SUPEVN			0xa
#define XGS_POE_REG_PORT_STAT(p)		(0xc + (p))
#define XGS_POE_REG_STAT_PWR			0x10
#define XGS_POE_REG_OPMD			0x12
#define XGS_POE_REG_DETENA			0x14
#define XGS_POE_REG_DETPB			0x18
#define XGS_POE_REG_PWRPB			0x19
#define XGS_POE_REG_RSTPB			0x1a
#define XGS_POE_REG_IPLSB(p)			(0x30 + (4 * (p)))
#define XGS_POE_REG_IPMSB(p)			(0x31 + (4 * (p)))
#define XGS_POE_REG_VPLSB(p)			(0x32 + (4 * (p)))
#define XGS_POE_REG_VPMSB(p)			(0x33 + (4 * (p)))
#define XGS_POE_REG_HPEN			0x44
#define XGS_POE_REG_PRIO_CR			0x80
#define XGS_POE_REG_PWR_CR(p)			(0x81 + (p))
#define XGS_POE_REG_TMP_PWR_CR(p)		(0x85 + (p))
#define XGS_POE_REG_PORT_PWR_CONS(p)		(0x92 + (p))
#define XGS_POE_REG_TOTAL_PWR_CALC		0x97
#define XGS_POE_REG_MAX_LED_GB			0x9f

#define XGS_POE_PORT_MAX_POWER_LIMIT		0x1e
#define XGS_POE_MODULE_MAX_GUARD_BAND_LIMIT	0xf
#define XGS_POE_FIXED_MODULE_POWER_BUDGET	0x3e
#define XGS_POE_MODULE_SUPPLY_EVENT_GOOD	0x32

#define XGS_POE_CHECK_MODULE_PORT_OFFSET(p)	((p) >= 0 && ((p) < (XGS_POE_MAX_PORTS_PER_MODULE)))

typedef enum xgs_poe_port_mode {
	_shutdown,
	_manual,
	_semi_auto,
	_auto,
} port_mode;

static int setup_i2c_bus(struct xgs_poe_handle *xpoeh, int bus, uint8_t dev)
{
	int rc = 0;

	if (xpoeh->xeh && bus == xpoeh->i2c_bus) {
		rc = xgs_eeprom_smbus_set_busaddr(xpoeh->xeh, dev);
		goto exit;
	}
	if (xpoeh->xeh)
		xgs_eeprom_close(xpoeh->xeh);
	xpoeh->xeh = xgs_eeprom_open(bus, 8, dev);
	if (!xpoeh->xeh)
		rc = -1;
exit:
	return rc;
}

static int _i2c_read(struct xgs_poe_handle *xpoeh, int bus, uint8_t dev, uint8_t addr, uint8_t *buff)
{
	int rc = 0;

	rc = setup_i2c_bus(xpoeh, bus, dev);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xpoeh->xeh, addr, buff);
exit:
	return rc;
}

static int _i2c_write(struct xgs_poe_handle *xpoeh, int bus, uint8_t dev, uint8_t addr, uint8_t buff)
{
	int rc = 0;

	rc = setup_i2c_bus(xpoeh, bus, dev);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_write(xpoeh->xeh, addr, buff);
exit:
	return rc;
}

static int xgs_poe_module_get_status(struct xgs_poe_handle *xpoeh,
				     struct xgs_poe_i2c_info *i2c_info, uint8_t *mod_status)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !mod_status)
		return XGS_ERRNO(ENODEV);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_SUPEVN, &buf);
	if (!ret)
		*mod_status = buf;
	return ret;
}

static int xgs_poe_module_get_guard_band(struct xgs_poe_handle *xpoeh,
					 struct xgs_poe_i2c_info *i2c_info, uint32_t *band_width)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !band_width)
		return XGS_ERRNO(ENODEV);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_MAX_LED_GB, &buf);
	if (!ret)
		*band_width = buf;
	return ret;
}

static int _xgs_poe_module_set_guard_band(struct xgs_poe_handle *xpoeh,
					  struct xgs_poe_i2c_info *i2c_info, uint32_t band_width)
{
	unsigned char buf;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	if (band_width > XGS_POE_MODULE_MAX_GUARD_BAND_LIMIT)
		return XGS_ERRNO(EINVAL);
	buf = (band_width & 0xff);
	return _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
			  XGS_POE_REG_MAX_LED_GB, buf);
}

static int xgs_poe_module_get_power_consumption(struct xgs_poe_handle *xpoeh,
						struct xgs_poe_i2c_info *i2c_info, uint32_t *power)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !power)
		return XGS_ERRNO(ENODEV);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_TOTAL_PWR_CALC, &buf);
	if (!ret)
		*power = buf;
	return ret;
}

static int xgs_poe_port_detection_classification_status(struct xgs_poe_handle *xpoeh,
							struct xgs_poe_i2c_info *i2c_info, uint8_t *detection,
							uint8_t *classification)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_PORT_STAT(i2c_info->poe_module_port), &buf);
	if (!ret) {
		*detection = (buf & 0x7);
		*classification = ((buf >> 4) & 0x7);
	}
	return ret;
}

static int xgs_poe_port_validate_detection_classification_status(struct xgs_poe_handle *xpoeh,
								 struct xgs_poe_i2c_info *i2c_info,
								 uint8_t *detection_valid,
								 uint8_t *classification_valid)
{
	uint8_t detection;
	uint8_t classification;
	int ret;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	*detection_valid = 0;
	*classification_valid = 0;
	ret = xgs_poe_port_detection_classification_status(xpoeh, i2c_info, &detection, &classification);
	if (ret)
		return ret;
	if (detection == 0x4)
		*detection_valid = 1;
	if (classification && classification != 0x7 && *detection_valid)
		*classification_valid = 1;
	return ret;
}

static int xgs_poe_port_get_power_limit(struct xgs_poe_handle *xpoeh,
					struct xgs_poe_i2c_info *i2c_info, uint32_t *power)
{
	unsigned char buf;
	uint32_t reg;
	int ret;
	uint8_t power_enabled;
	uint8_t power_good;

	if (!xpoeh || !i2c_info || !power)
		return XGS_ERRNO(ENODEV);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _xgs_poe_port_get_power_status(xpoeh, i2c_info, &power_enabled, &power_good);
	if (ret)
		return ret;
	if (power_enabled && power_good)
		reg = XGS_POE_REG_TMP_PWR_CR(i2c_info->poe_module_port);
	else
		reg = XGS_POE_REG_PWR_CR(i2c_info->poe_module_port);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			reg, &buf);
	if (!ret)
		*power = buf;
	return ret;
}

static int _xgs_poe_module_get_info(struct xgs_poe_handle *xpoeh,
				    struct xgs_poe_i2c_info *i2c_info, struct xgs_poe_module_info *mod_info)
{
	uint32_t power;
	uint32_t allocated_power = 0;
	int i;
	int ret;

	if (!xpoeh || !i2c_info || !mod_info)
		return XGS_ERRNO(ENODEV);
	mod_info->mod_type = xpoeh->simple;
	if (xgs_poe_module_get_status(xpoeh, i2c_info, &mod_info->mod_status))
		return XGS_ERRNO(EINVAL);
	mod_info->power_budget = XGS_POE_FIXED_MODULE_POWER_BUDGET;
	ret = xgs_poe_module_get_power_consumption(xpoeh, i2c_info, &mod_info->consumed_pse_power);
	if (ret)
		return ret;
	mod_info->guard_band = 0;
	if (!xpoeh->simple) {
		ret = xgs_poe_module_get_guard_band(xpoeh, i2c_info, &mod_info->guard_band);
		if (ret)
			return ret;
		for (i = 0; i < XGS_POE_MAX_PORTS_PER_MODULE; i++) {
			i2c_info->poe_module_port = i;
			ret = xgs_poe_port_get_power_limit(xpoeh, i2c_info, &power);
			if (ret)
				return ret;
			allocated_power += power;
		}
	}
	mod_info->allocated_pse_power_budget = allocated_power;
	ret = xgs_poe_module_get_power_consumption(xpoeh, i2c_info, &mod_info->consumed_pse_power);
	return ret;
}

static int _xgs_poe_port_set_priority(struct xgs_poe_handle *xpoeh,
				      struct xgs_poe_i2c_info *i2c_info, port_priority priority)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_PRIO_CR, &buf);
	if (ret)
		return ret;
	buf &= ~(0x3 << (i2c_info->poe_module_port * 2));
	buf |= (priority << (i2c_info->poe_module_port * 2));
	return _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
		       XGS_POE_REG_PRIO_CR, buf);
}

static int xgs_poe_port_get_priority(struct xgs_poe_handle *xpoeh,
				     struct xgs_poe_i2c_info *i2c_info, uint8_t *priority)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !priority)
		return XGS_ERRNO(ENODEV);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_PRIO_CR, &buf);
	if (ret)
		return ret;
	buf = (buf >> i2c_info->poe_module_port  * 2) & 0x3;
	if (buf == LOW || buf == MEDIUM || buf == HIGH) {
		*priority = buf;
		return 0;
	}
	return XGS_ERRNO(EINVAL);
}

static int xgs_poe_port_enable_detection_classification(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info)
{
	unsigned char buf;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	buf = ((1 << (4 + i2c_info->poe_module_port)) | (1 << i2c_info->poe_module_port));
	return _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
		       XGS_POE_REG_DETPB, buf);
}

static int _xgs_poe_port_get_power_status(struct xgs_poe_handle *xpoeh,
					  struct xgs_poe_i2c_info *i2c_info, uint8_t *power_enabled,
					  uint8_t *power_good)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !power_enabled || !power_good)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_STAT_PWR, &buf);
	if (!ret) {
		*power_enabled = (buf >> i2c_info->poe_module_port) & 0x1;
		*power_good = (buf >> (i2c_info->poe_module_port + 4)) & 0x1;
	}
	return ret;
}

static int _xgs_poe_port_configure_mode(struct xgs_poe_handle *xpoeh,
					struct xgs_poe_i2c_info *i2c_info, port_mode mode)
{
	unsigned char buf;
	int ret;
	int max_wait_time_s = 12;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_OPMD, &buf);
	if (ret)
		return ret;
	buf &= ~(0x3 << (i2c_info->poe_module_port * 2));
	buf |= (mode << (i2c_info->poe_module_port * 2));
	ret = _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
			 XGS_POE_REG_OPMD, buf);
	if (mode == _manual) {
		do {
			xgs_usleep(1000000);
			max_wait_time_s--;
			if (!max_wait_time_s)
				return XGS_ERRNO(EBUSY);
			ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
					XGS_POE_REG_DETENA, &buf);
			if (ret)
				break;
		} while (((buf >> i2c_info->poe_module_port) & 0x1) || ((buf >>  (4 + i2c_info->poe_module_port)) & 0x1));
	}
	return ret;
}

static int _xgs_poe_port_control(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info, port_control control)
{
	unsigned char buf = 0;
	int ret;
	int count = 300;
	uint8_t power_enabled = 0;
	uint8_t power_good = 0;
	uint8_t detection;
	uint8_t classification;
	port_mode mode = _auto;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(EINVAL);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	switch (control) {
	case OFF:
		ret = xgs_poe_port_detection_classification_status(xpoeh, i2c_info, &detection, &classification);
		if (ret)
			return ret;
		ret = _xgs_poe_port_get_power_status(xpoeh, i2c_info, &power_enabled, &power_good);
		if (ret)
			return ret;
		if (detection == 0x4 && (!power_good && !power_enabled)) {
			mode = _manual;
			ret = _xgs_poe_port_configure_mode(xpoeh, i2c_info, mode);
			if (ret)
				return ret;
		}
		buf = (1 << (4 + i2c_info->poe_module_port));
		ret = _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
				 XGS_POE_REG_PWRPB, buf);
		return ret;
	case ON:
			mode = _auto;
			ret = _xgs_poe_port_configure_mode(xpoeh, i2c_info, mode);
		if (ret)
			return ret;
		buf = (1 << i2c_info->poe_module_port);
		ret = _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
				 XGS_POE_REG_PWRPB, buf);
		if (ret)
			return ret;
		ret = xgs_poe_port_enable_detection_classification(xpoeh, i2c_info);
		if (ret)
			return ret;
		break;
	case RESET:
		buf = (1 << i2c_info->poe_module_port);
		ret = _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
				 XGS_POE_REG_RSTPB, buf);
		if (ret)
			return ret;
		xgs_usleep(3000000);
		ret = xgs_poe_port_enable_detection_classification(xpoeh, i2c_info);
		if (ret)
			return ret;
		do {
			xgs_usleep(10000);
			ret = _xgs_poe_port_get_power_status(xpoeh, i2c_info, &power_enabled, &power_good);
			if (ret)
				return ret;
			if (power_good && power_enabled)
				break;
			count--;
		} while (count);
		if (!count)
			return XGS_ERRNO(ENOTSUP);
		break;
	default:
		return XGS_ERRNO(EINVAL);
	}

	return 0;
}

static int _xgs_poe_port_set_power_limit(struct xgs_poe_handle *xpoeh,
					 struct xgs_poe_i2c_info *i2c_info, uint32_t power)
{
	unsigned char buf;
	uint8_t detection;
	uint8_t classification;
	int ret;
	port_control control;
	uint8_t power_good;
	uint8_t power_enabled;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(ENODEV);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	if (power > XGS_POE_PORT_MAX_POWER_LIMIT)
		return XGS_ERRNO(EINVAL);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);

	buf = (power & 0xff);
	ret = _i2c_write(xpoeh, i2c_info->bus, i2c_info->dev,
			 XGS_POE_REG_PWR_CR(i2c_info->poe_module_port), buf);
	if (ret)
		return ret;
	ret = _xgs_poe_port_get_power_status(xpoeh, i2c_info, &power_enabled,
					     &power_good);
	if (ret)
		return ret;
	if (!power_enabled && !power_good)
		return 0;

	control = RESET;
	ret = _xgs_poe_port_control(xpoeh, i2c_info, control);
	if (ret)
		return ret;

	ret = xgs_poe_port_detection_classification_status(xpoeh, i2c_info, &detection,
							   &classification);
	if (ret)
		return ret;
	if (detection == 0x4 && (classification && classification != 0x7)) {
		ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
				XGS_POE_REG_TMP_PWR_CR(i2c_info->poe_module_port), &buf);
		if (ret)
			return ret;
		if (buf > power)
			return XGS_ERRNO(EINVAL);
		if (buf == 1 && power != 1)
			return XGS_ERRNO(EINVAL);
	} else {
		return XGS_ERRNO(ENOTSUP);
	}
	return 0;
}

static int xgs_poe_port_get_instantaeous_voltage(struct xgs_poe_handle *xpoeh,
						 struct xgs_poe_i2c_info *i2c_info, uint32_t *voltage)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !voltage)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_VPLSB(i2c_info->poe_module_port), &buf);
	if (!ret)
		*voltage = buf;
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_VPMSB(i2c_info->poe_module_port), &buf);
	if (!ret)
		*voltage |= (buf << 8);
	return ret;
}

static int xgs_poe_port_get_instantaeous_current(struct xgs_poe_handle *xpoeh,
						 struct xgs_poe_i2c_info *i2c_info, uint32_t *current)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !current)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_IPLSB(i2c_info->poe_module_port), &buf);
	if (!ret)
		*current = buf;
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_IPMSB(i2c_info->poe_module_port), &buf);
	if (!ret)
		*current |= (buf << 8);
	return ret;
}

static int xgs_poe_port_get_instantaeous_power(struct xgs_poe_handle *xpoeh,
					       struct xgs_poe_i2c_info *i2c_info, uint32_t *power)
{
	unsigned char buf;
	int ret;

	if (!xpoeh || !i2c_info || !power)
		return XGS_ERRNO(ENODEV);
	if (!XGS_POE_CHECK_MODULE_PORT_OFFSET(i2c_info->poe_module_port))
		return XGS_ERRNO(EINVAL);
	ret = _i2c_read(xpoeh, i2c_info->bus, i2c_info->dev,
			XGS_POE_REG_PORT_PWR_CONS(i2c_info->poe_module_port), &buf);
	if (!ret)
		*power = buf;
	return ret;
}

static int _xgs_poe_port_get_info(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info,
				  struct xgs_poe_port_info *port_info)
{
	int ret;

	if (!xpoeh || !i2c_info || !port_info)
		return XGS_ERRNO(ENODEV);
	port_info->mod_type = xpoeh->simple;
	ret = _xgs_poe_port_get_power_status(xpoeh, i2c_info, &port_info->power_enabled,
					     &port_info->power_good);
	if (ret)
		return ret;
	port_info->allocated_power_limit = 0;
	if (!xpoeh->simple) {
		ret = xgs_poe_port_get_power_limit(xpoeh, i2c_info, &port_info->allocated_power_limit);
		if (ret)
			return ret;
	}
	ret = xgs_poe_port_get_instantaeous_voltage(xpoeh, i2c_info,
						    &port_info->instantaneous_voltage);
	if (ret)
		return ret;
	ret = xgs_poe_port_get_instantaeous_current(xpoeh, i2c_info,
						    &port_info->instantaneous_current);
	if (ret)
		return ret;
	ret = xgs_poe_port_get_instantaeous_power(xpoeh, i2c_info,
						  &port_info->instantaneous_consumed_power);
	if (ret)
		return ret;
	port_info->priority = 0;
	if (!xpoeh->simple) {
		ret = xgs_poe_port_get_priority(xpoeh, i2c_info, &port_info->priority);
		if (ret)
			return ret;
	}
	ret = xgs_poe_port_detection_classification_status(xpoeh, i2c_info, &port_info->detection_status,
							   &port_info->classified_power_class);
	if (ret)
		return ret;
	ret = xgs_poe_port_validate_detection_classification_status(xpoeh, i2c_info, &port_info->detection_valid,
								    &port_info->classification_valid);
	return ret;
}

static int xgs_poe_get_phy_i2c_info(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info, int phy)
{
	int rc = 0;
	int bus;
	int dev;
	int poe_module_port;
	const char *poe;
	const char *me;
	char key[128];

	if (!xpoeh || !i2c_info) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	memset(i2c_info, 0, sizeof(struct xgs_poe_i2c_info));
	xpoeh->simple = 0;
	me = xgs_plt_get_me(xpoeh->xph);
	snprintf(key, sizeof(key), "%s.phy%d.poe", me, phy);
	poe = xgs_plt_get(xpoeh->xph, key);
	if (!poe) {
		snprintf(key, sizeof(key), "%s.phy%d.poe2", me, phy);
		poe = xgs_plt_get(xpoeh->xph, key);
		xpoeh->simple = 2;
	}
	if (!poe) {
		rc = -2;
		goto exit;
	}
	rc = sscanf(poe, "i2c1:%i:%i:%i", &bus, &dev, &poe_module_port);
	if (rc != 3) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = 0;
	i2c_info->bus = bus;
	i2c_info->dev = dev;
	i2c_info->poe_module_port = poe_module_port;
exit:
	return rc;
}

static int xgs_poe_get_port_i2c_info(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info, const char *port)
{
	int rc = 0;
	int phy;

	if (!xpoeh || !i2c_info) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_plt_find_phy_from_label(xpoeh->xph, port, &phy);
	if (rc < 0)
		goto exit;
	rc = xgs_poe_get_phy_i2c_info(xpoeh, i2c_info, phy);
exit:
	return rc;
}

static int xgs_poe_get_module_i2c_info(struct xgs_poe_handle *xpoeh, struct xgs_poe_i2c_info *i2c_info, int bus)
{
	int rc = 0;
	int p;
	int phy_count;

	if (!xpoeh || !i2c_info)
		return XGS_ERRNO(EINVAL);
	phy_count = xgs_plt_get_phy_count(xpoeh->xph);
	if (phy_count < 0) {
		rc = XGS_ERRNO(EINVAL);
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		rc = xgs_poe_get_phy_i2c_info(xpoeh, i2c_info, p);
		if (rc == -2)
			continue;
		if (rc < 0)
			goto exit;
		if (i2c_info->bus == bus) {
			i2c_info->poe_module_port = -EINVAL;
			goto exit;
		}
	}
	rc = XGS_ERRNO(EINVAL);
exit:
	return rc;
}

int xgs_poe_module_get_info(struct xgs_poe_handle *xpoeh, uint16_t mod_id, struct xgs_poe_module_info *mod_info)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh || !mod_info)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_module_i2c_info(xpoeh, &i2c_info, mod_id))
		return XGS_ERRNO(EINVAL);
	return _xgs_poe_module_get_info(xpoeh, &i2c_info, mod_info);
}

static int add_module(struct xgs_poe_handle *xpoeh, uint16_t mod_id)
{
	int rc = 0;
	int i;

	for (i = 0; i < xpoeh->poe_module_count; i++) {
		if (xpoeh->poe_mod_ids[i] == mod_id)
			goto exit;
	}
	i = xpoeh->poe_module_count + 1;
	if (i >= MAX_MODULE_COUNT) {
		rc = XGS_ERRNO(EINVAL);
		goto exit;
	}
	xpoeh->poe_mod_ids[xpoeh->poe_module_count] = mod_id;
	xpoeh->poe_module_count = i;
exit:
	return rc;
}

int xgs_poe_module_get_modules(struct xgs_poe_handle *xpoeh, const uint16_t **mod_id, int *count)
{
	int rc = 0;
	int serrno;
	int p;
	int phy_count;
	struct xgs_poe_i2c_info ii;

	if (!xpoeh || !count)
		return XGS_ERRNO(EINVAL);
	if (xpoeh->poe_module_count > 0) {
		*count = xpoeh->poe_module_count;
		*mod_id = xpoeh->poe_mod_ids;
		goto exit;
	}
	if (xpoeh->poe_module_count == -2) {
		rc = XGS_ERRNO(ENODEV);
		goto exit;
	}
	if (xpoeh->poe_module_count < 0) {
		rc = XGS_ERRNO(EINVAL);
		goto exit;
	}
	if (!xpoeh->poe_mod_ids)
		xpoeh->poe_mod_ids = calloc(MAX_MODULE_COUNT, sizeof(uint16_t));
	if (!xpoeh->poe_mod_ids)
		goto error_exit;
	xpoeh->poe_module_count = 0;
	phy_count = xgs_plt_get_phy_count(xpoeh->xph);
	if (phy_count < 0)
		goto error_exit;
	for (p = 0; p < phy_count; p++) {
		rc = xgs_poe_get_phy_i2c_info(xpoeh, &ii, p);
		if (rc == -2)
			continue;
		if (rc < 0)
			goto error_exit;
		rc = add_module(xpoeh, ii.bus);
		if (rc < 0)
			goto error_exit;
	}
	if (!xpoeh->poe_module_count) {
		rc = XGS_ERRNO(ENODEV);
		xpoeh->poe_module_count = -2;
		goto exit;
	}
	*count = xpoeh->poe_module_count;
	*mod_id = xpoeh->poe_mod_ids;
	rc = 0;
	goto exit;
error_exit:
	serrno = errno;
	if (xpoeh->poe_mod_ids)
		free(xpoeh->poe_mod_ids);
	xpoeh->poe_mod_ids = NULL;
	errno = serrno;
exit:
	return rc;
}

int xgs_poe_module_set_guard_band(struct xgs_poe_handle *xpoeh, uint16_t mod_id, uint32_t band_width)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_module_i2c_info(xpoeh, &i2c_info, mod_id))
		return XGS_ERRNO(EINVAL);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	return _xgs_poe_module_set_guard_band(xpoeh, &i2c_info, band_width);
}

int xgs_poe_port_get_info(struct xgs_poe_handle *xpoeh, const char *port, struct xgs_poe_port_info *port_info)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port))
		return XGS_ERRNO(EINVAL);
	if (!port)
		return XGS_ERRNO(EINVAL);
	return _xgs_poe_port_get_info(xpoeh, &i2c_info, port_info);
}

int xgs_poe_get_all_ports(struct xgs_poe_handle *xpoeh, const char ***ports, int *port_count)
{
	int rc = 0;
	int serrno;
	int p;
	int phy_count;
	struct xgs_poe_i2c_info ii;

	if (!xpoeh || !ports || !port_count) {
		rc = XGS_ERRNO(EINVAL);
		goto exit;
	}
	if (xpoeh->port_count > 0) {
		*port_count = xpoeh->port_count;
		*ports = xpoeh->ports;
		goto exit;
	}
	if (xpoeh->port_count == -2) {
		rc = XGS_ERRNO(ENODEV);
		goto exit;
	}
	if (xpoeh->port_count < 0) {
		rc = XGS_ERRNO(EINVAL);
		goto exit;
	}
	if (!xpoeh->ports)
		xpoeh->ports = calloc(MAX_PORT_COUNT, sizeof(const char *));
	if (!xpoeh->ports)
		goto error_exit;
	xpoeh->port_count = 0;
	phy_count = xgs_plt_get_phy_count(xpoeh->xph);
	if (phy_count < 0)
		goto error_exit;
	for (p = 0; p < phy_count; p++) {
		rc = xgs_poe_get_phy_i2c_info(xpoeh, &ii, p);
		if (rc == -2)
			continue;
		if (rc < 0)
			goto error_exit;
		xpoeh->ports[xpoeh->port_count] = xgs_plt_find_label_from_phy(xpoeh->xph, p);
		xpoeh->port_count++;
		if (xpoeh->port_count > MAX_PORT_COUNT)
			goto error_exit;
	}
	if (!xpoeh->port_count) {
		rc = XGS_ERRNO(ENODEV);
		xpoeh->port_count = -2;
		goto exit;
	}
	*port_count = xpoeh->port_count;
	*ports = xpoeh->ports;
	rc = 0;
	goto exit;

error_exit:
	serrno = errno;
	xpoeh->port_count = -1;
	if (xpoeh->ports)
		free(xpoeh->ports);
	xpoeh->ports = NULL;
	rc = XGS_ERRNO(EINVAL);
	errno = serrno;
exit:
	return rc;
}

int xgs_poe_module_get_ports(struct xgs_poe_handle *xpoeh, uint16_t mod_id, struct xgs_poe_module_ports *ports, int *count)
{
	int rc = 0;
	int p;
	int phy_count;
	struct xgs_poe_i2c_info ii;

	if (!xpoeh || !ports || !count)
		return XGS_ERRNO(EINVAL);
	*count = 0;
	memset(ports, 0, sizeof(struct xgs_poe_module_ports));
	phy_count = xgs_plt_get_phy_count(xpoeh->xph);
	if (phy_count < 0)
		goto exit;
	for (p = 0; p < phy_count; p++) {
		rc = xgs_poe_get_phy_i2c_info(xpoeh, &ii, p);
		if (rc == -2)
			continue;
		if (rc < 0)
			goto exit;
		if (ii.bus == mod_id) {
			ports->port[*count] = xgs_plt_find_label_from_phy(xpoeh->xph, p);
			(*count)++;
			if (*count > XGS_POE_MAX_PORTS_PER_MODULE) {
				rc = XGS_ERRNO(EINVAL);
				goto exit;
			}
		}
	}
	rc = 0;
	if (!*count)
		rc = XGS_ERRNO(ENODEV);
exit:
	return rc;
}

int xgs_poe_port_control(struct xgs_poe_handle *xpoeh, const char *port, port_control control)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(EINVAL);
	if (!port)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port))
		return XGS_ERRNO(EINVAL);
	return _xgs_poe_port_control(xpoeh, &i2c_info, control);
}

int xgs_poe_port_set_priority(struct xgs_poe_handle *xpoeh, const char *port, port_priority priority)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(EINVAL);
	if (!port)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port))
		return XGS_ERRNO(EINVAL);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	return _xgs_poe_port_set_priority(xpoeh, &i2c_info, priority);
}

int xgs_poe_port_set_power_limit(struct xgs_poe_handle *xpoeh, const char *port, uint32_t power)
{
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(EINVAL);
	if (!port)
		return XGS_ERRNO(EINVAL);
	if (xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port))
		return XGS_ERRNO(EINVAL);
	if (xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	return _xgs_poe_port_set_power_limit(xpoeh, &i2c_info, power);
}

int xgs_poe_port_get_power_status(struct xgs_poe_handle *xpoeh, const char *port, uint8_t *power_enabled, uint8_t *power_good)
{
	int ret;
	struct xgs_poe_i2c_info i2c_info;

	if (!xpoeh)
		return XGS_ERRNO(ENODEV);
	if (!port)
		return XGS_ERRNO(EINVAL);
	ret = xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port);
	if (ret)
		return ret;
	return _xgs_poe_port_get_power_status(xpoeh, &i2c_info, power_enabled, power_good);
}

int xgs_poe_port_get_power_mode(struct xgs_poe_handle *xpoeh, const char *port, int *mode)
{
	int ret;
	struct xgs_poe_i2c_info i2c_info;
	uint8_t buf;
	int bit;

	if (!xpoeh)
		return XGS_ERRNO(ENODEV);
	if (!port)
		return XGS_ERRNO(EINVAL);
	ret = xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port);
	if (ret)
		return ret;
	if (!xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	ret = _i2c_read(xpoeh, i2c_info.bus, i2c_info.dev,
			XGS_POE_REG_HPEN, &buf);
	if (ret)
		return ret;
	bit = (buf >> i2c_info.poe_module_port) & 1;
	*mode = 'F';
	if (bit)
		*mode = 'T';

	return 0;
}

int xgs_poe_port_set_power_mode(struct xgs_poe_handle *xpoeh, const char *port, int mode)
{
	int ret;
	struct xgs_poe_i2c_info i2c_info;
	uint8_t buf;

	if (!xpoeh)
		return XGS_ERRNO(ENODEV);
	if (!port)
		return XGS_ERRNO(EINVAL);
	ret = xgs_poe_get_port_i2c_info(xpoeh, &i2c_info, port);
	if (ret)
		return ret;
	if (!xpoeh->simple)
		return XGS_ERRNO(ENOTSUP);
	ret = _i2c_read(xpoeh, i2c_info.bus, i2c_info.dev,
			XGS_POE_REG_HPEN, &buf);
	if (ret)
		return ret;
	buf &= ~BIT(i2c_info.poe_module_port);
	if (mode == 'T')
		buf |= BIT(i2c_info.poe_module_port);
	ret = _i2c_write(xpoeh, i2c_info.bus, i2c_info.dev,
			 XGS_POE_REG_HPEN, buf);
	if (ret)
		return ret;
	ret = _xgs_poe_port_control(xpoeh, &i2c_info, OFF);
	if (ret)
		return ret;
	ret = _xgs_poe_port_control(xpoeh, &i2c_info, ON);

	return ret;
}
