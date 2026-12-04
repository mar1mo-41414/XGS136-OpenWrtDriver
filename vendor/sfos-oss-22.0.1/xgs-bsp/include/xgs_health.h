/*
 * xgs-reg.h
 * Header file for register read/write library for Sophos XGS platforms
 *
 * ----------------------------------------------
 * Copyright (C) 2020 Sophos
 * ----------------------------------------------
 */

#ifndef __XGS_HEALTH_H__
#define __XGS_HEALTH_H__

#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <stddef.h>
#include "xgs_reg.h"

/*
 * npu_read_free_ram
 * Reads the amount of free RAM on the NPU via Linux sysinfo facilities
 *
 * Params:
 * buff (char *): pointer to string buffer
 * bufflen (int): length of buff
 *
 * Return:
 * 0 on success, -1 on failure
 *
 * Outputs:
 * ret populated with string containing amount of memory available.
 * Basically the MemAvailable line in /proc/meminfo without the
 * "MemAvailable:" part and the whitespace in front of the actual value.
 */
int npu_read_free_ram(char *ret, int retlen);

// Read temperature sensors

// Read power data sensor

/*
 * Struct that contains the data for TX2 PSBS activity CSRs
 */
struct tx2_power_data {
    uint64_t psbs_activity;
    uint32_t psbs_accum0;
    uint32_t psbs_accum1;
    uint32_t psbs_accum2;
    uint32_t psbs_accum3;
};

/*
 * Struct to store power data read from the PAC1932 on TX1 platform
 */
struct tx1_power_data {
    uint32_t count;
    uint64_t accum_1;
    uint64_t accum_2;
    uint16_t vbus_1;
    uint16_t vbus_2;
    uint16_t vbus_avg_1;
    uint16_t vbus_avg_2;
    uint16_t vsense_1;
    uint16_t vsense_2;
    uint16_t vsense_avg_1;
    uint16_t vsense_avg_2;
    uint32_t vpower_1;
    uint32_t vpower_2;
};

/*
 * tx1_open_pac_bus
 * Initializes the global pacbus I2C bus handle
 *
 * Outputs:
 * @return 0 on success
 * @return -1 on failure
 */
int tx1_open_pac_bus();
void tx1_close_pac_bus();

#endif