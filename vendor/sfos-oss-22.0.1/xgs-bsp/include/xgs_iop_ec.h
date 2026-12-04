/*
 * Copyright 2023 Sophos
 */

/**
 * @file xgs_iop_ec.h
 *
 * This is an API to allow simple read and write access to the EC
 * registers on Topaz.
 *
 */

#ifndef __XGS_IOP_EC_H__
#define __XGS_IOP_EC_H__

/**
 * An opaque handle used to manage the iop API.
 */
struct xgs_iop_handle;

struct xgs_iop_handle *xgs_iop_open(void);
void xgs_iop_close(struct xgs_iop_handle *xih);
int xgs_iop_ec_read(struct xgs_iop_handle *xih, uint8_t reg, uint8_t *data);
int xgs_iop_ec_write(struct xgs_iop_handle *xih, uint8_t reg, uint8_t data);

#endif
