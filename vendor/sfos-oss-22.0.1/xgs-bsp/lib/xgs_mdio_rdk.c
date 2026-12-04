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
#include <mqueue.h>
#include <errno.h>
#include <string.h>
#include <dlfcn.h>
#include "xgs_platform_internal.h"
#include "xgs_platform.h"
#include "xgs_mdio_internal.h"

#define BUSADDR_MASK   0x1f
#define SMIREG_MASK    0x1f
#define XSMIREG_MASK   0xffff
#define DEV_MASK       0x1f
#define BUS_MASK       0xff

struct xgs_mdio_handle {
	struct xgs_ies_mdio_handle *ximh;
	int bus;
};

int xgs_mdio_load_ies_rpc_port(void)
{
	int rc = 0;
	FILE *f = NULL;
	char buf[256];
	char *b;

	f = popen("xgs-gr-ispf.sh", "r");
	if (!f) {
		rc = -1;
		goto exit;
	}
	b = fgets(buf, sizeof(buf), f);
	pclose(f);
	f = NULL;
	if (!b) {
		rc = -1;
		goto exit;
	}
	buf[strlen(buf) - 1] = 0;
	rc = setenv("IES_SERVER_PORT_FILE", b, 1);
exit:
	return rc;
}

void (*xgs_mdio_ies_load_xgs_pointer)(struct xgs_ies_ops **opsp, int outside_init);
static struct xgs_ies_ops *ops;
static void *libiesclient;
static void *libiesshim;

int xgs_mdio_load_ies_library(int outside_ies_init)
{
	int rc = 0;

	if (ops)
		goto exit;
	ops = calloc(1, sizeof(struct xgs_ies_ops));
	if (!ops) {
		rc = -1;
		goto exit;
	}
	/* if the init is outside of this load then the library is already loaded. */
	if (!outside_ies_init) {
		rc = xgs_mdio_load_ies_rpc_port();
		if (rc < 0)
			goto exit;
		libiesclient = dlopen("libiesclient-60cs.so", RTLD_NOW | RTLD_GLOBAL);
		if (!libiesclient) {
			fprintf(stderr, "%s: dlopen failed libiesclient.so %s\n", __func__, dlerror());
			rc = -1;
			goto exit;
		}
	}
	libiesshim = dlopen("libiesshim.so", RTLD_NOW | RTLD_GLOBAL);
	if (!libiesshim) {
		fprintf(stderr, "%s: dlopen failed libiesshim.so %s\n", __func__, dlerror());
		rc = -1;
		goto exit;
	}
	xgs_mdio_ies_load_xgs_pointer = dlsym(libiesshim, "xgs_mdio_ies_load_xgs_pointer");
	if (!xgs_mdio_ies_load_xgs_pointer) {
		fprintf(stderr, "%s: dlsym failed %s\n", __func__, dlerror());
		rc = -1;
		goto exit;
	}
	xgs_mdio_ies_load_xgs_pointer(&ops, outside_ies_init);

	rc = 0;

exit:
	if (rc < 0) {
		if (libiesshim) {
			dlclose(libiesshim);
			libiesshim = NULL;
		}
		if (libiesclient) {
			dlclose(libiesclient);
			libiesclient = NULL;
		}
	}
	return rc;
}

void xgs_mdio_close(struct xgs_mdio_handle *xmh)
{
	if (xmh) {
		if (xmh->ximh)
			ops->xgs_ies_mdio_close(xmh->ximh);
		free(xmh);
	}
}

struct xgs_mdio_handle *xgs_mdio_open(int bus)
{
	int rc;
	struct xgs_mdio_handle *xmh = NULL;
	int serrno;

	if (!ops) {
		rc = xgs_mdio_load_ies_library(0);
		if (rc < 0)
			goto error_exit;
	}
	xmh = calloc(1, sizeof(struct xgs_mdio_handle));
	if (!xmh)
		goto error_exit;
	if (bus < 0 || bus > 5) {
		errno = EINVAL;
		goto error_exit;
	}
	xmh->bus = bus;
	if (ops && ops->xgs_ies_mdio_open)
		xmh->ximh = ops->xgs_ies_mdio_open(bus);
	if (!xmh->ximh)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	xgs_mdio_close(xmh);
	xmh = NULL;
	errno = serrno;
exit:
	return xmh;
}

static int mdio_read22_rdk(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t *data)
{
	int rc;

	if (ops && ops->xgs_ies_mdio_read22) {
		rc = ops->xgs_ies_mdio_read22(xmh->ximh, busaddr, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

int xgs_mdio_read22(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t *data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = mdio_read22_rdk(xmh, busaddr, reg, data);
exit:
	return rc;
}

static int mdio_write22_rdk(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t data)
{
	int rc;

	if (ops && ops->xgs_ies_mdio_write22) {
		rc = ops->xgs_ies_mdio_write22(xmh->ximh, busaddr, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

int xgs_mdio_write22(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = mdio_write22_rdk(xmh, busaddr, reg, data);
exit:
	return rc;
}

static int mdio_read45_rdk(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data)
{
	int rc;

	if (ops && ops->xgs_ies_mdio_read45) {
		rc = ops->xgs_ies_mdio_read45(xmh->ximh, busaddr, dev, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

int xgs_mdio_read45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & XSMIREG_MASK) != reg ||
	    (dev & DEV_MASK) != dev) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = mdio_read45_rdk(xmh, busaddr, dev, reg, data);
exit:
	return rc;
}

static int mdio_write45_rdk(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data)
{
	int rc;

	if (ops && ops->xgs_ies_mdio_write45) {
		rc = ops->xgs_ies_mdio_write45(xmh->ximh, busaddr, dev, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

int xgs_mdio_write45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & XSMIREG_MASK) != reg ||
	    (dev & DEV_MASK) != dev) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = mdio_write45_rdk(xmh, busaddr, dev, reg, data);
exit:
	return rc;
}

int xgs_mdio_read22_1543(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint16_t page, uint8_t reg, uint16_t *data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = mdio_write22_rdk(xmh, busaddr, 22, page);
	if (rc < 0)
		goto exit;
	rc = mdio_read22_rdk(xmh, busaddr, reg, data);
exit:
	return rc;
}

int xgs_mdio_write22_1543(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint16_t page, uint8_t reg, uint16_t data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}

	rc = mdio_write22_rdk(xmh, busaddr, 22, page);
	if (rc < 0)
		goto exit;
	rc = mdio_write22_rdk(xmh, busaddr, reg, data);
exit:
	return rc;
}

int xgs_mdio_set_mode(struct xgs_mdio_handle *xmh, uint8_t mode)
{
	return 0;
}

int xgs_mdio_write22_read22_uio(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t wdata, uint16_t *rdata)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint8_t dev, uint16_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_queue_counters(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_read_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint16_t page, uint8_t reg, uint16_t *data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint8_t dev, uint16_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_queue_counters(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_write_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint16_t page, uint8_t reg, uint16_t data)
{
	errno = ENOTSUP;
	return -1;
}

int xgs_mdio_wait_for_switch_bus_ready(int timeout)
{
	return 0;
}

int xgs_ies_i2c_close(struct xgs_ies_i2c_handle *xiih)
{
	int rc = 0;

	if (ops && ops->xgs_ies_i2c_close) {
		ops->xgs_ies_i2c_close(xiih);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

struct xgs_ies_i2c_handle *xgs_ies_i2c_open(int bus)
{
	int rc = 0;
	struct xgs_ies_i2c_handle *xiih = NULL;

	if (!ops) {
		rc = xgs_mdio_load_ies_library(0);
		if (rc < 0)
			goto exit;
	}

	if (ops && ops->xgs_ies_i2c_open) {
		xiih = ops->xgs_ies_i2c_open(bus);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return xiih;
}

int xgs_ies_i2c_read(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t *data)
{
	int rc = 0;

	if (ops && ops->xgs_ies_i2c_read) {
		rc = ops->xgs_ies_i2c_read(xiih, busaddr, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}

int xgs_ies_i2c_write(struct xgs_ies_i2c_handle *xiih, uint8_t busaddr, uint8_t reg, uint8_t data)
{
	int rc = 0;

	if (ops && ops->xgs_ies_i2c_write) {
		rc = ops->xgs_ies_i2c_write(xiih, busaddr, reg, data);
		goto exit;
	}

	errno = ENOTSUP;
	rc = -1;
	goto exit;

exit:
	return rc;
}
