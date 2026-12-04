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
#include "xgs_mq.h"

#define BUSADDR_MASK   0x1f
#define SMIREG_MASK    0x1f
#define XSMIREG_MASK   0xffff
#define DEV_MASK       0x1f
#define BUS_MASK       0xff

#define START_OF_SWITCH_BUSES (8)

#define MDIO_RESOURCE "/mvmdio-uio-genRdWr"
#define MDIO_PHY_RESOURCE "/mvmdio-uio-phy"
#define CPSS_RESOURCE "/mvmdio-cpss-genRdWr"
#define FAST_RESOURCE "/mvmdio-cpss-fast"

static uint64_t seqn;

struct xgs_mdio_handle {
	int fd;
	int bus;
	sem_t *sem_mdio;
	sem_t *sem_mdio_phy;
	sem_t *sem_fast;
	struct xgs_mq_int mqi;
	int switch_id;
	int switch_bus;
	int seqn;
};

#define CL45_FLAG BIT(30)

struct xgs_mdio_data {
	int bus;
	int dev;
	int reg;
	uint16_t data;
};

static int find_switch_id_from_bus(struct xgs_plt_handle *xph, int bus, int *switch_id, int *switch_bus)
{
	int rc = 0;
	int dev = 0;
	int found = 0;
	int lb;
	int ub;
	char key[128];
	const char *me;

	me = xgs_plt_get_me(xph);
	dev = 0;
	while (dev < 5 && !found) {
		snprintf(key, sizeof(key), "%s.device%d.mdio_offset", me, dev);
		rc = xgs_plt_get_int(xph, key, &lb);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "%s.device%d.mdio_offset", me, dev + 1);
		rc = xgs_plt_get_int(xph, key, &ub);
		if (rc < 0)
			ub = 128;
		if (bus >= lb && bus < ub) {
			found = 1;
			continue;
		}
		dev++;
	}
	if (!found) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*switch_bus = bus - lb;
	snprintf(key, sizeof(key), "%s.device%d.id", me, dev);
	rc = xgs_plt_get_int(xph, key, switch_id);
exit:
	return rc;
}

static int find_switch_info(struct xgs_mdio_handle *xmh)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	rc = find_switch_id_from_bus(xph, xmh->bus, &xmh->switch_id, &xmh->switch_bus);
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

void xgs_mdio_close(struct xgs_mdio_handle *xmh)
{
	if (xmh) {
		if (xmh->seqn > 0)
			seqn &= ~((uint64_t)1 << xmh->seqn);
		if (xmh->fd > -1)
			close(xmh->fd);
		if (xmh->sem_mdio && xmh->sem_mdio != SEM_FAILED)
			sem_close(xmh->sem_mdio);
		if (xmh->sem_mdio_phy && xmh->sem_mdio_phy != SEM_FAILED)
			sem_close(xmh->sem_mdio_phy);
		if (xmh->sem_fast && xmh->sem_fast != SEM_FAILED)
			sem_close(xmh->sem_fast);
		xgs_mq_nwa_close_int(&xmh->mqi);
		free(xmh);
	}
}

static int find_free_seqn(void)
{
	int i = 1;

	while ((((uint64_t)1 << i) & seqn) && (i < 64))
		i++;
	if (i == 64)
		return -1;
	seqn |= (uint64_t)1 << i;
	return i;
}

static int open_uio_mdio(struct xgs_mdio_handle *xmh)
{
	int rc = -1;

	xmh->fd = open("/dev/mvmdio-uio", O_RDWR);
	if (xmh->fd < 0)
		goto exit;
	xmh->sem_mdio = sem_open(MDIO_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xmh->sem_mdio == SEM_FAILED)
		goto exit;
	xmh->sem_mdio_phy = sem_open(MDIO_PHY_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xmh->sem_mdio_phy == SEM_FAILED)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int open_mq_mdio(struct xgs_mdio_handle *xmh)
{
	int rc = -1;

	xmh->sem_mdio = sem_open(CPSS_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xmh->sem_mdio == SEM_FAILED)
		goto exit;
	xmh->sem_fast = sem_open(FAST_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xmh->sem_fast == SEM_FAILED)
		goto exit;
	rc = find_switch_info(xmh);
	if (rc < 0)
		goto exit;
	xmh->seqn = find_free_seqn();
	if (xmh->seqn < 0)
		goto exit;
	rc = xgs_mq_nwa_open_int(&xmh->mqi, xmh->seqn);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

struct xgs_mdio_handle *xgs_mdio_open(int bus)
{
	int rc;
	struct xgs_mdio_handle *xmh = NULL;
	int serrno;

	xmh = calloc(1, sizeof(struct xgs_mdio_handle));
	if (!xmh)
		goto error_exit;
	xmh->mqi.nwa_qd_server = -1;
	xmh->mqi.nwa_qd_client = -1;
	xmh->fd = -1;
	if ((bus & BUS_MASK) != bus) {
		errno = EINVAL;
		goto error_exit;
	}
	xmh->bus = bus;
	if (bus < START_OF_SWITCH_BUSES) {
		rc = open_uio_mdio(xmh);
		if (rc < 0)
			goto error_exit;
	} else {
		rc = open_mq_mdio(xmh);
		if (rc < 0)
			goto error_exit;
	}
	goto exit;

error_exit:
	serrno = errno;
	xgs_mdio_close(xmh);
	xmh = NULL;
	errno = serrno;
exit:
	return xmh;
}

static int mdio_read22_uio(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t *data)
{
	struct xgs_mdio_data rrw;
	int rc;

	memset(&rrw, 0, sizeof(rrw));

	rrw.bus = xmh->bus;
	rrw.dev = busaddr;
	rrw.reg = reg;

	rc = read(xmh->fd, (char *)&rrw, sizeof(rrw));

	*data = rrw.data;

	return rc;
}

static int mdio_read22_mq(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t *data)
{
	int rc = 0;
	int count;
	int idata;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "mdio %d 22 %d %d read %d",
			 xmh->switch_id, xmh->switch_bus, busaddr, reg);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xmh->mqi);
	if (rc < 0)
		goto exit;
	count = sscanf(in_buffer, "OK %i", &idata);
	if (count != 1) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*data = idata & 0xffff;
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
		return -1;
	}

	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			return rc;
		rc = mdio_read22_uio(xmh, busaddr, reg, data);
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_read22_mq(xmh, busaddr, reg, data);
	sem_post(xmh->sem_mdio);
exit:
	return rc;
}

static int mdio_write22_uio(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t data)
{
	struct xgs_mdio_data rrw;
	int rc;

	memset(&rrw, 0, sizeof(rrw));

	rrw.bus = xmh->bus;
	rrw.dev = busaddr;
	rrw.reg = reg;
	rrw.data = data;

	rc = write(xmh->fd, (char *)&rrw, sizeof(rrw));

	return rc;
}

static int mdio_write22_mq(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t data)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "mdio %d 22 %d %d write %d %d",
			 xmh->switch_id, xmh->switch_bus, busaddr, reg, data);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xmh->mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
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
		return -1;
	}

	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			return rc;
		rc = mdio_write22_uio(xmh, busaddr, reg, data);
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_write22_mq(xmh, busaddr, reg, data);
	sem_post(xmh->sem_mdio);
exit:
	return rc;
}

static int mdio_read45_mq(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data)
{
	int rc = 0;
	int count;
	int idata;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "mdio %d 45 %d %d read %d %d",
			 xmh->switch_id, xmh->switch_bus, busaddr, dev, reg);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xmh->mqi);
	if (rc < 0)
		goto exit;
	count = sscanf(in_buffer, "OK %i", &idata);
	if (count != 1) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*data = idata & 0xffff;
exit:
	return rc;
}

int xgs_mdio_read45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t *data)
{
	struct xgs_mdio_data rrw;
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & XSMIREG_MASK) != reg ||
	    (dev & DEV_MASK) != dev) {
		errno = EINVAL;
		return -1;
	}
	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			goto exit;
		memset(&rrw, 0, sizeof(rrw));
		rrw.bus = xmh->bus;
		rrw.dev = busaddr;
		rrw.reg = CL45_FLAG | (dev << 16) | reg;
		rc = read(xmh->fd, (char *)&rrw, sizeof(rrw));
		*data = rrw.data;
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		goto exit;
	rc = mdio_read45_mq(xmh, busaddr, dev, reg, data);
	sem_post(xmh->sem_mdio);
exit:
	return rc;
}

int xgs_mdio_set_mode(struct xgs_mdio_handle *xmh, uint8_t mode)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (xmh->bus < START_OF_SWITCH_BUSES)
		goto exit;

	if (mode) {
		rc = sem_wait(xmh->sem_fast);
		if (rc < 0)
			return rc;
	}

	count = snprintf(out_buffer, sizeof(out_buffer), "mdio_fast_mode %d %d",
			 xmh->switch_id, mode);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xmh->mqi);
	if (rc < 0)
		goto exit;
	if (!mode)
		sem_post(xmh->sem_fast);
	rc = 0;
exit:
	if (rc)
		sem_post(xmh->sem_fast);
	return rc;
}

static int mdio_write45_mq(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "mdio %d 45 %d %d write %d %d %d",
			 xmh->switch_id, xmh->switch_bus, busaddr, dev, reg, data);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xmh->mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_mdio_write45(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint16_t reg, uint16_t data)
{
	struct xgs_mdio_data rrw;
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & XSMIREG_MASK) != reg ||
	    (dev & DEV_MASK) != dev) {
		errno = EINVAL;
		return -1;
	}
	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			goto exit;
		memset(&rrw, 0, sizeof(rrw));
		rrw.bus = xmh->bus;
		rrw.dev = busaddr;
		rrw.reg = CL45_FLAG | (dev << 16) | reg;
		rrw.data = data;
		rc = write(xmh->fd, (char *)&rrw, sizeof(rrw));
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		goto exit;
	rc = mdio_write45_mq(xmh, busaddr, dev, reg, data);
	sem_post(xmh->sem_mdio);
exit:
	return rc;
}

#define CMD_REG 0
#define DATA_REG 1
#define BUSY_BIT BIT(15)

static int wait_for_not_busy(struct xgs_mdio_handle *xmh, uint8_t busaddr)
{
	int rc = 0;
	uint16_t value;
	int timeout = 1000;

	rc = mdio_read22_uio(xmh, busaddr, CMD_REG, &value);
	if (rc < 0)
		goto exit;
	while (value & BUSY_BIT && timeout) {
		rc = mdio_read22_uio(xmh, busaddr, CMD_REG, &value);
		if (rc < 0)
			goto exit;
		timeout--;
	}
	if (!timeout) {
		fprintf(stderr, "%s: timeout in wait\n", __func__);
		rc = -1;
	}
exit:
	return rc;
}

static int mdio_read_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t cmd;

	rc = wait_for_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | 1 << 12 | 2 << 10 | dev << 5 | reg;
	rc = mdio_write22_uio(xmh, busaddr, CMD_REG, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_read22_uio(xmh, busaddr, DATA_REG, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_mdio_read_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_read_switch(xmh, busaddr, dev, reg, data);
	sem_post(xmh->sem_mdio);

	return rc;
}

static int mdio_write_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	int rc;
	uint16_t cmd;

	rc = wait_for_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | 1 << 12 | 1 << 10 | dev << 5 | reg;
	rc = mdio_write22_uio(xmh, busaddr, DATA_REG, data);
	if (rc < 0)
		goto exit;
	rc = mdio_write22_uio(xmh, busaddr, CMD_REG, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_mdio_write_switch(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_write_switch(xmh, busaddr, dev, reg, data);

	sem_post(xmh->sem_mdio);

	return rc;
}

#define LED_CONTROL (0x16)

int xgs_mdio_read_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (reg & 7) << 12;
	rc = mdio_write_switch(xmh, busaddr, dev, LED_CONTROL, lc);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	rc = mdio_read_switch(xmh, busaddr, dev, LED_CONTROL, data);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	*data &= 0x7ff;
	sem_post(xmh->sem_mdio);

	return rc;
}

int xgs_mdio_write_switch_led(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (1 << 15) | ((reg & 7) << 12) | (data & 0x7ff);
	rc = mdio_write_switch(xmh, busaddr, dev, LED_CONTROL, lc);

	sem_post(xmh->sem_mdio);

	return rc;
}

#define QUEUE_CONTROL (0x1c)

int xgs_mdio_read_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & 0x7f) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (reg & 0x7f) << 8;
	rc = mdio_write_switch(xmh, busaddr, dev, QUEUE_CONTROL, lc);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	rc = mdio_read_switch(xmh, busaddr, dev, QUEUE_CONTROL, data);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	*data &= 0xff;
	sem_post(xmh->sem_mdio);

	return rc;
}

int xgs_mdio_write_switch_queue(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & 0x7f) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (1 << 15) | ((reg & 0x7f) << 8) | (data & 0xff);
	rc = mdio_write_switch(xmh, busaddr, dev, QUEUE_CONTROL, lc);

	sem_post(xmh->sem_mdio);

	return rc;
}

#define QUEUE_COUNTER (0x1b)

int xgs_mdio_read_switch_queue_counters(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & 0xf) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (reg & 0xf) << 12;
	rc = mdio_write_switch(xmh, busaddr, dev, QUEUE_COUNTER, lc);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	rc = mdio_read_switch(xmh, busaddr, dev, QUEUE_COUNTER, data);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	*data &= 0x1ff;
	sem_post(xmh->sem_mdio);

	return rc;
}

#define FC_CONTROL (0x02)

int xgs_mdio_read_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & 0x7f) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (reg & 0x7f) << 8;
	rc = mdio_write_switch(xmh, busaddr, dev, FC_CONTROL, lc);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	rc = mdio_read_switch(xmh, busaddr, dev, FC_CONTROL, data);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		return rc;
	}
	*data &= 0xff;
	sem_post(xmh->sem_mdio);

	return rc;
}

int xgs_mdio_write_switch_fc(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t dev, uint8_t reg, uint16_t data)
{
	int rc;
	uint16_t lc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev ||
	    (reg & 0x7f) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	lc = (1 << 15) | ((reg & 0x7f) << 8) | (data & 0xff);
	rc = mdio_write_switch(xmh, busaddr, dev, FC_CONTROL, lc);

	sem_post(xmh->sem_mdio);

	return rc;
}

#define DEV_CONTROL          (0x1c)
#define DEV_CONTROL_SMI_CMD  (0x18)
#define DEV_CONTROL_SMI_DATA (0x19)

static int wait_for_dev_not_busy(struct xgs_mdio_handle *xmh, uint8_t busaddr)
{
	int rc = 0;
	uint16_t value;
	int timeout = 1000;

	rc = mdio_read_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, &value);
	if (rc < 0)
		goto exit;
	while (value & BUSY_BIT && timeout) {
		rc = mdio_read_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, &value);
		if (rc < 0)
			goto exit;
		timeout--;
	}
	if (!timeout) {
		fprintf(stderr, "%s: timeout in wait\n", __func__);
		rc = -1;
	}
exit:
	return rc;
}

int xgs_mdio_read_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint8_t dev, uint16_t reg, uint16_t *data)
{
	int rc;
	uint16_t cmd;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio_phy);
	if (rc < 0)
		return rc;
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0) {
		sem_post(xmh->sem_mdio_phy);
		return rc;
	}
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, reg);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (0 << 10) | ((port & 0x1f) << 5) | (dev & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (2 << 10) | ((port & 0x1f) << 5) | (dev & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_read_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	sem_post(xmh->sem_mdio);
	sem_post(xmh->sem_mdio_phy);
	return rc;
}

int xgs_mdio_write_switch_dev(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint8_t dev, uint16_t reg, uint16_t data)
{
	int rc;
	uint16_t cmd;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (dev & BUSADDR_MASK) != dev) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio_phy);
	if (rc < 0)
		return rc;
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0) {
		sem_post(xmh->sem_mdio_phy);
		return rc;
	}
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, reg);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (0 << 10) | ((port & 0x1f) << 5) | (dev & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, data);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (1 << 10) | ((port & 0x1f) << 5) | (dev & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	sem_post(xmh->sem_mdio);
	sem_post(xmh->sem_mdio_phy);
	return rc;
}

int xgs_mdio_read_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			     uint8_t port, uint16_t page, uint8_t reg, uint16_t *data)
{
	int rc;
	uint16_t cmd;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio_phy);
	if (rc < 0)
		return rc;
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0) {
		sem_post(xmh->sem_mdio_phy);
		return rc;
	}
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, page);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (1 << 10) | (1 << 12) | ((port & 0x1f) << 5) | 0x16;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (2 << 10) | (1 << 12) | ((port & 0x1f) << 5) | (reg & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_read_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	sem_post(xmh->sem_mdio);
	sem_post(xmh->sem_mdio_phy);
	return rc;
}

int xgs_mdio_write_switch_phy(struct xgs_mdio_handle *xmh, uint8_t busaddr,
			      uint8_t port, uint16_t page, uint8_t reg, uint16_t data)
{
	int rc;
	uint16_t cmd;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio_phy);
	if (rc < 0)
		return rc;
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0) {
		sem_post(xmh->sem_mdio_phy);
		return rc;
	}
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, page);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (1 << 10) | (1 << 12) | ((port & 0x1f) << 5) | 0x16;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_DATA, data);
	if (rc < 0)
		goto exit;
	cmd = BUSY_BIT | (1 << 10) | (1 << 12) | ((port & 0x1f) << 5) | (reg & 0x1f);
	rc = mdio_write_switch(xmh, busaddr, DEV_CONTROL, DEV_CONTROL_SMI_CMD, cmd);
	if (rc < 0)
		goto exit;
	rc = wait_for_dev_not_busy(xmh, busaddr);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	sem_post(xmh->sem_mdio);
	sem_post(xmh->sem_mdio_phy);
	return rc;
}

int xgs_mdio_write22_1543(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint16_t page, uint8_t reg, uint16_t data)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			return rc;
		rc = mdio_write22_uio(xmh, busaddr, 22, page);
		if (rc < 0) {
			sem_post(xmh->sem_mdio);
			goto exit;
		}
		rc = mdio_write22_uio(xmh, busaddr, reg, data);
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_write22_mq(xmh, busaddr, 22, page);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = mdio_write22_mq(xmh, busaddr, reg, data);
	sem_post(xmh->sem_mdio);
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
		return -1;
	}

	if (xmh->bus < START_OF_SWITCH_BUSES) {
		rc = sem_wait(xmh->sem_mdio);
		if (rc < 0)
			return rc;
		rc = mdio_write22_uio(xmh, busaddr, 22, page);
		if (rc < 0) {
			sem_post(xmh->sem_mdio);
			goto exit;
		}
		rc = mdio_read22_uio(xmh, busaddr, reg, data);
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_write22_mq(xmh, busaddr, 22, page);
	if (rc < 0) {
		sem_post(xmh->sem_mdio);
		goto exit;
	}
	rc = mdio_read22_mq(xmh, busaddr, reg, data);
	sem_post(xmh->sem_mdio);
exit:
	return rc;
}

int xgs_mdio_write22_read22_uio(struct xgs_mdio_handle *xmh, uint8_t busaddr, uint8_t reg, uint16_t wdata, uint16_t *rdata)
{
	int rc;

	if (!xmh ||
	    (busaddr & BUSADDR_MASK) != busaddr ||
	    (reg & SMIREG_MASK) != reg) {
		errno = EINVAL;
		return -1;
	}

	rc = sem_wait(xmh->sem_mdio);
	if (rc < 0)
		return rc;
	rc = mdio_write22_uio(xmh, busaddr, reg, wdata);
	if (rc < 0)
		goto exit;
	rc = mdio_read22_uio(xmh, busaddr, reg, rdata);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	sem_post(xmh->sem_mdio);
	return rc;
}
