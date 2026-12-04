/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>

#include "xgs_1us_sensors.h"

#define XGS_1US_SENSORS_ADDRWIDTH (8)
#define XGS_1US_SENSORS_BUSADDRESS (0x60)

#ifndef BIT
#define BIT(x)          (1 << (x))
#endif

/* probe bus 0 and bus 1 for the CPLD */
struct xgs_eeprom_handle *xgs_1us_sensor_open(void)
{
	struct xgs_eeprom_handle *xih = NULL;
	int bus = 0;
	uint32_t block_id = 0;

	xih = xgs_eeprom_open(bus, XGS_1US_SENSORS_ADDRWIDTH, XGS_1US_SENSORS_BUSADDRESS);
	if (!xih) {
		bus = 1;
		xih = xgs_eeprom_open(bus, XGS_1US_SENSORS_ADDRWIDTH, XGS_1US_SENSORS_BUSADDRESS);
		if (!xih)
			goto exit;
	}
	xgs_1us_sensor_read_block_id(xih, &block_id);
	if (block_id != 0xb002 && block_id != 0xb082) {
		if (bus == 1) {
			xgs_eeprom_close(xih);
			xih = NULL;
			goto exit;
		}
		xgs_eeprom_close(xih);
		bus = 1;
		xih = xgs_eeprom_open(bus, XGS_1US_SENSORS_ADDRWIDTH, XGS_1US_SENSORS_BUSADDRESS);
		if (!xih)
			goto exit;
		xgs_1us_sensor_read_block_id(xih, &block_id);
		if (block_id != 0xb002 && block_id != 0xb082) {
			xgs_eeprom_close(xih);
			xih = NULL;
			goto exit;
		}
	}

exit:
	return xih;
}

int xgs_1us_sensor_read_version(struct xgs_eeprom_handle *xih, uint32_t *version)
{
	int rc = 0;
	uint8_t data;

	*version = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x00, &data);
	if (rc < 0)
		goto exit;
	*version |= data << 24;
	rc = xgs_eeprom_smbus_read(xih, 0x01, &data);
	if (rc < 0)
		goto exit;
	*version |= data << 16;
	rc = xgs_eeprom_smbus_read(xih, 0x02, &data);
	if (rc < 0)
		goto exit;
	*version |= data;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_block_id(struct xgs_eeprom_handle *xih, uint32_t *block_id)
{
	int rc = 0;
	uint8_t data;

	*block_id = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x04, &data);
	if (rc < 0)
		goto exit;
	*block_id |= data << 8;
	rc = xgs_eeprom_smbus_read(xih, 0x03, &data);
	if (rc < 0)
		goto exit;
	*block_id |= data;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_cpu_temperature(struct xgs_eeprom_handle *xih, float *temperature)
{
	int rc = 0;
	uint8_t lo;
	uint8_t hi;

	*temperature = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x07, &lo);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xih, 0x08, &hi);
	if (rc < 0)
		goto exit;
	*temperature = (float)hi + (float)lo * 0.125;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_npu_temperature(struct xgs_eeprom_handle *xih, float *temperature)
{
	int rc = 0;
	uint8_t lo;
	uint8_t hi;

	*temperature = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x0a, &lo);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xih, 0x09, &hi);
	if (rc < 0)
		goto exit;
	*temperature = (float)hi + (float)lo * 0.125;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_inlet_temperature(struct xgs_eeprom_handle *xih, float *temperature)
{
	int rc = 0;
	uint8_t lo;
	uint8_t hi;

	*temperature = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x0c, &lo);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xih, 0x0b, &hi);
	if (rc < 0)
		goto exit;
	*temperature = (float)hi + (float)lo * 0.125;
	if (*temperature > 128.0)
		*temperature -= 255.0;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_80_sensor_read_temperature(struct xgs_eeprom_handle *xih, float *outtemp, float *intemp)
{
	int rc = 0;
	uint8_t lo;
	uint8_t hi;
	int16_t stemp;

	rc = xgs_eeprom_smbus_read(xih, 0x0b, &lo);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xih, 0x0c, &hi);
	if (rc < 0)
		goto exit;
	stemp = (hi << 3) | (lo >> 5);
	if (hi & BIT(7))
		stemp |= 0x1f << 11;
	*outtemp = (float)stemp * 0.125;

	rc = xgs_eeprom_smbus_read(xih, 0x07, &lo);
	if (rc < 0)
		goto exit;
	rc = xgs_eeprom_smbus_read(xih, 0x08, &hi);
	if (rc < 0)
		goto exit;
	stemp = (hi << 3) | (lo >> 5);
	if (hi & BIT(7))
		stemp |= 0x1f << 11;
	*intemp = (float)stemp * 0.125;

	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_minimum_fan_speed(struct xgs_eeprom_handle *xih, int *speed)
{
	int rc = 0;
	uint8_t data;

	*speed = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x16, &data);
	if (rc < 0)
		goto exit;
	*speed = data * 300;
	rc = 0;
exit:
	return rc;
}

static int sort_uint8(const void *a, const void *b)
{
	return (int)(*(uint8_t *)a) - (int)(*(uint8_t *)a);
}

int xgs_1us_sensor_read_fan0_speed(struct xgs_eeprom_handle *xih, int *speed)
{
	int rc = 0;
	int i;
	uint8_t data[5];

	*speed = 0;
	for (i = 0; i < 5; i++) {
		rc = xgs_eeprom_smbus_read(xih, 0x0d, &data[i]);
		if (rc < 0)
			goto exit;
	}
	qsort(data, 5, 1, sort_uint8);
	*speed = data[2] * 300;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_fan0_under_flag(struct xgs_eeprom_handle *xih, int *flag)
{
	int rc = 0;
	uint8_t data;

	*flag = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x14, &data);
	if (rc < 0)
		goto exit;
	*flag = data & 1;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_clear_fan0_under_flag(struct xgs_eeprom_handle *xih)
{
	int rc = 0;

	rc = xgs_eeprom_smbus_write(xih, 0x14, 1);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_fan1_speed(struct xgs_eeprom_handle *xih, int *speed)
{
	int rc = 0;
	int i;
	uint8_t data[5];

	*speed = 0;
	for (i = 0; i < 5; i++) {
		rc = xgs_eeprom_smbus_read(xih, 0x0e, &data[i]);
		if (rc < 0)
			goto exit;
	}
	qsort(data, 5, 1, sort_uint8);
	*speed = data[2] * 300;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_fan1_under_flag(struct xgs_eeprom_handle *xih, int *flag)
{
	int rc = 0;
	uint8_t data;

	*flag = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x15, &data);
	if (rc < 0)
		goto exit;
	*flag = data & 1;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_clear_fan1_under_flag(struct xgs_eeprom_handle *xih)
{
	int rc = 0;

	rc = xgs_eeprom_smbus_write(xih, 0x15, 1);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_reset_flag0(struct xgs_eeprom_handle *xih, int *flag)
{
	int rc = 0;
	uint8_t data;

	*flag = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x11, &data);
	if (rc < 0)
		goto exit;
	*flag = data & 1;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_clear_reset_flag0(struct xgs_eeprom_handle *xih)
{
	int rc = 0;
	uint32_t block_id = 0;
	uint8_t clear_value = 0;

	xgs_1us_sensor_read_block_id(xih, &block_id);
	if (block_id == 0xb082)
		clear_value = 1;
	rc = xgs_eeprom_smbus_write(xih, 0x11, clear_value);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_reset_flag1(struct xgs_eeprom_handle *xih, int *flag)
{
	int rc = 0;
	uint8_t data;

	*flag = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x12, &data);
	if (rc < 0)
		goto exit;
	*flag = data & 1;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_clear_reset_flag1(struct xgs_eeprom_handle *xih)
{
	int rc = 0;
	uint32_t block_id = 0;
	uint8_t clear_value = 0;

	xgs_1us_sensor_read_block_id(xih, &block_id);
	if (block_id == 0xb082)
		clear_value = 1;
	rc = xgs_eeprom_smbus_write(xih, 0x12, clear_value);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_1us_sensor_read_power_supplies_good(struct xgs_eeprom_handle *xih, int *internal, int *external)
{
	int rc = 0;
	uint8_t data;

	*internal = 0;
	*external = 0;
	rc = xgs_eeprom_smbus_read(xih, 0x13, &data);
	if (rc < 0)
		goto exit;
	*internal = data & 1;
	*external = (data >> 1) & 1;
	rc = 0;
exit:
	return rc;
}
