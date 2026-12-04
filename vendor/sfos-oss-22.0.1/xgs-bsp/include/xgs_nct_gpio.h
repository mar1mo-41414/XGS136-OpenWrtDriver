/*
 * Copyright 2023 Sophos
 */

/**
 * @file xgs_iop_ec.h
 *
 * This is an API to allow simple read and write access to the NCT
 * Super IO registers on Topaz.
 *
 */

#ifndef __XGS_NCT_GPIO_H__
#define __XGS_NCT_GPIO_H__

/**
 * An opaque handle used to manage the nct API.
 */
struct xgs_nct_handle;

struct xgs_nct_handle *xgs_nct_open(void);
void xgs_nct_close(struct xgs_nct_handle *xnh);
int xgs_nct_ia_readb(struct xgs_nct_handle *xnh, uint8_t dev, uint8_t reg, uint8_t *data);
int xgs_nct_ia_writeb(struct xgs_nct_handle *xnh, uint8_t dev, uint8_t reg, uint8_t data);
int xgs_nct_pin_set(struct xgs_nct_handle *xnh, uint8_t pin, int data);
int xgs_nct_pin_get(struct xgs_nct_handle *xnh, uint8_t pin, int *data);

#endif
