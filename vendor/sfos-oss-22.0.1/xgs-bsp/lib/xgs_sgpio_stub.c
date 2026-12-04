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
#include <mqueue.h>
#include <errno.h>
#include <string.h>
#include "xgs_platform_internal.h"
#include "xgs_platform.h"

struct xgs_sgpio_handle {
	int device;
};

struct xgs_sgpio_handle *xgs_sgpio_open(int device)
{
	struct xgs_sgpio_handle *xsgh = NULL;

	return xsgh;
}

void xgs_sgpio_close(struct xgs_sgpio_handle *xsgh)
{
}

int xgs_sgpio_read_pin(struct xgs_sgpio_handle *xsgh, int pin, int *data)
{
		errno = ENOTSUP;
		return -1;
}

int xgs_sgpio_write_pin(struct xgs_sgpio_handle *xsgh, int pin, int data)
{
		errno = ENOTSUP;
		return -1;
}

int xgs_sgpio_write_pins(struct xgs_sgpio_handle *xsgh, uint32_t pins, uint32_t data)
{
		errno = ENOTSUP;
		return -1;
}
