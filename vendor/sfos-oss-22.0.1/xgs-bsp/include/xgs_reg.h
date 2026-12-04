/*
 * xgs-reg.h
 * Header file for register read/write library for Sophos XGS platforms
 *
 * ----------------------------------------------
 * Copyright (C) 2020 Sophos
 * ----------------------------------------------
 */

#ifndef __XGS_REG_H__
#define __XGS_REG_H__

#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <stddef.h>

enum npu_class {
    TX98XX,
    TX96XX,
    TX83XX,
    CN913X
};

// Library setup and teardown functions
int xgs_reg_init();
void xgs_reg_close();

// Core CSR read functions for Octeon TX NPUs
int tx_csr_read8_by_paddr(uint64_t addr, uint64_t *reg);
int tx_csr_read4_by_paddr(uint64_t addr, uint32_t *reg);
int tx_csr_read2_by_paddr(uint64_t addr, uint16_t *reg);
int tx_csr_write8_by_paddr(uint64_t addr, uint64_t val);
int tx_csr_write4_by_paddr(uint64_t addr, uint32_t val);
int tx_csr_write2_by_paddr(uint64_t addr, uint16_t val);

#endif
