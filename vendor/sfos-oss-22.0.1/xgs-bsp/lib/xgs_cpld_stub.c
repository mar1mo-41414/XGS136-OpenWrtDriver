/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <ctype.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <errno.h>
#include <linux/types.h>

#include "xgs_cpld.h"
#include "xgs_spi_cpld.h"
#include "xgs_mdio_cpld.h"
#include "xgs_eeprom.h"

void xgs_cpld_close(struct xgs_cpld_handle *xch)
{
	return;
}

struct xgs_cpld_handle *xgs_cpld_open(void)
{
	errno = ENOTSUP;
	return NULL;
}

int xgs_cpld_read(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_cpld_write(struct xgs_cpld_handle *xch, int cpld_name, uint8_t reg, uint32_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_cpld_set_mode(struct xgs_cpld_handle *xch, int cpld_name, uint8_t mode)
{
	errno = ENOTSUP;
	return -1;
}
