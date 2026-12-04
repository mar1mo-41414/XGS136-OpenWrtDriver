/*
 * Copyright 2020 Sophos
 */

/**
 * @file xgs_1us_sensors.h
 *
 * This is an API to allow simple access from X86 to the 1US sensors
 * that are in the CPLD.
 *
 */

#ifndef __XGS_1US_SENSORS_H__
#define __XGS_1US_SENSORS_H__

#include <stdint.h>
#include "xgs_eeprom.h"

/**
 * Open an EEPROM device handle for 1US sensor access.
 *
 * Open an EEPROM device handle for 1US sensor access. This function
 * finds the correct BUS to open the EEPROM handle for access to the
 * 1US CPLD from X86.
 *
 * @return The handle used for the EEPROM access on success.
 * @return NULL on failure.
 */
struct xgs_eeprom_handle *xgs_1us_sensor_open(void);

/**
 * Close the EEPROM device handle.
 *
 * @param xih The handle for the EEPROM API.
 */
static inline void xgs_1us_sensors_close(struct xgs_eeprom_handle *xih)
{
	xgs_eeprom_close(xih);
}

/**
 * Read the CPLD version.
 *
 * Read the CPLD version. This version number should match the version
 * read from ARM using the CPLD API in register 1.
 *
 * @param xih The handle for the 1US sensor API.
 * @param version The pointer to the version variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_version(struct xgs_eeprom_handle *xih, uint32_t *version);

/**
 * Read the CPLD block ID.
 *
 * Read the CPLD block ID. This block ID number should match the
 * version read from ARM using the CPLD API in register 0.
 *
 * @param xih The handle for the 1US sensor API.
 * @param blodk_id The pointer to the block ID variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_block_id(struct xgs_eeprom_handle *xih, uint32_t *block_id);

/**
 * Read the CPU temperature.
 *
 * Read the CPU temperature. The temperature is in degrees Celsius.
 *
 * @param xih The handle for the 1US sensor API.
 * @param temperature The pointer to the temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_cpu_temperature(struct xgs_eeprom_handle *xih, float *temperature);

/**
 * Read the NPU temperature.
 *
 * Read the NPU temperature. The temperature is in degrees Celsius.
 *
 * @param xih The handle for the 1US sensor API.
 * @param temperature The pointer to the temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_npu_temperature(struct xgs_eeprom_handle *xih, float *temperature);

/**
 * Read the inlet/outlet temperature on 1US-80.
 *
 * Read the outlet temperature. The temperature is in degrees Celsius.
 * Only on the 1U-80 platform.
 *
 * @param xih The handle for the 1US sensor API.
 * @param temperature The pointer to the temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_80_sensor_read_temperature(struct xgs_eeprom_handle *xih, float *outtemp, float *intemp);

/**
 * Read the inlet temperature.
 *
 * Read the inlet temperature. The temperature is in degrees Celsius.
 * Only on the original 1US platform.
 *
 * @param xih The handle for the 1US sensor API.
 * @param temperature The pointer to the temperature variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_inlet_temperature(struct xgs_eeprom_handle *xih, float *temperature);

/**
 * Read the minimum fan speed.
 *
 * Read the minimum fan speed. The speed at which the CPLD will flag a
 * fan as under speed. The speed is in RPM.
 *
 * @param xih The handle for the 1US sensor API.
 * @param speed The pointer to the speed variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_minimum_fan_speed(struct xgs_eeprom_handle *xih, int *speed);

/**
 * Read the fan 0 speed.
 *
 * Read the fan 0 speed. The speed is in RPM.
 *
 * @param xih The handle for the 1US sensor API.
 * @param speed The pointer to the speed variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_fan0_speed(struct xgs_eeprom_handle *xih, int *speed);

/**
 * Read the fan 0 under speed flag.
 *
 * Read the fan 0 under speed flag. If the flag is 1, fan 0 has
 * experienced an under speed event since the last time the flag has
 * been cleared.
 *
 * @param xih The handle for the 1US sensor API.
 * @param flag The pointer to the flag variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_fan0_under_flag(struct xgs_eeprom_handle *xih, int *flag);

/**
 * Clear the fan 0 under speed flag.
 *
 * Clear the fan 0 under speed flag to 0. If the fan is still
 * underspeed the flag will immediately be set again.
 *
 * @param xih The handle for the 1US sensor API.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_clear_fan0_under_flag(struct xgs_eeprom_handle *xih);

/**
 * Read the fan 1 speed.
 *
 * Read the fan 1 speed. The speed is in RPM.
 *
 * @param xih The handle for the 1US sensor API.
 * @param speed The pointer to the speed variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_fan1_speed(struct xgs_eeprom_handle *xih, int *speed);

/**
 * Read the fan 1 under speed flag.
 *
 * Read the fan 1 under speed flag. If the flag is 1, fan 1 has
 * experienced an under speed event since the last time the flag has
 * been cleared.
 *
 * @param xih The handle for the 1US sensor API.
 * @param flag The pointer to the flag variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_fan1_under_flag(struct xgs_eeprom_handle *xih, int *flag);

/**
 * Clear the fan 1 under speed flag.
 *
 * Clear the fan 1 under speed flag to 0. If the fan is still
 * underspeed the flag will immediately be set again.
 *
 * @param xih The handle for the 1US sensor API.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_clear_fan1_under_flag(struct xgs_eeprom_handle *xih);

/**
 * Read the 10 second reset flag 0.
 *
 * Read the 10 second reset flag 0. If the reset button is held for
 * more than 10 seconds the flag will be set to 1.
 *
 * @param xih The handle for the 1US sensor API.
 * @param flag The pointer to the flag variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_reset_flag0(struct xgs_eeprom_handle *xih, int *flag);

/**
 * Clear the 10 second reset flag 0.
 *
 * Clear the 10 second reset flag 0.
 *
 * @param xih The handle for the 1US sensor API.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_clear_reset_flag0(struct xgs_eeprom_handle *xih);

/**
 * Read the 10 second reset flag 1.
 *
 * Read the 10 second reset flag 1. If the reset button is held for
 * more than 10 seconds the flag will be set to 1.
 *
 * @param xih The handle for the 1US sensor API.
 * @param flag The pointer to the flag variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_reset_flag1(struct xgs_eeprom_handle *xih, int *flag);

/**
 * Clear the 10 second reset flag 1.
 *
 * Clear the 10 second reset flag 1.
 *
 * @param xih The handle for the 1US sensor API.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_clear_reset_flag1(struct xgs_eeprom_handle *xih);

/**
 * Read the power supplies good flags.
 *
 * Read the power supplies good flags. If the flag is 1 the supply is
 * bad and if the flag is 0 the supply is good. The external supply
 * may not be present and will be flagged as bad when not present.
 *
 * @param xih The handle for the 1US sensor API.
 * @param internal The pointer to the internal flag variable.
 * @param external The pointer to the internal flag variable.
 * @return 0 on success.
 * @return -1 on failure with errno set.
 */
int xgs_1us_sensor_read_power_supplies_good(struct xgs_eeprom_handle *xih, int *internal, int *external);

#endif
