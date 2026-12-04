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

struct xgs_sgpio_handle {
	struct xgs_mq_int mqi;
	int device;
	int switch_id;
};

static int find_switch_info(struct xgs_sgpio_handle *xsgh)
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	char key[128];
	const char *me;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device%d.id", me, xsgh->device);
	rc = xgs_plt_get_int(xph, key, &xsgh->switch_id);
exit:
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

static int sgpio_fast_mode(struct xgs_sgpio_handle *xsgh, int mode)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!xsgh) {
		errno = EINVAL;
		goto exit;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "gpio_fast_mode %d %d",
			 xsgh->switch_id, mode);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xsgh->mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

struct xgs_sgpio_handle *xgs_sgpio_open(int device)
{
	int rc;
	int serrno;
	struct xgs_sgpio_handle *xsgh = NULL;

	xsgh = calloc(1, sizeof(struct xgs_sgpio_handle));
	if (!xsgh)
		goto error_exit;
	xsgh->device = device;
	xsgh->mqi.nwa_qd_server = -1;
	xsgh->mqi.nwa_qd_client = -1;
	rc = find_switch_info(xsgh);
	if (rc < 0)
		goto error_exit;
	rc = xgs_mq_nwa_open_int(&xsgh->mqi, 0);
	if (rc < 0)
		goto error_exit;
	rc = sgpio_fast_mode(xsgh, 1);
	if (rc < 0)
		goto error_exit;
	goto exit;

error_exit:
	serrno = errno;
	if (xsgh) {
		xgs_mq_nwa_close_int(&xsgh->mqi);
		free(xsgh);
		xsgh = NULL;
		errno = serrno;
	}
exit:
	return xsgh;
}

void xgs_sgpio_close(struct xgs_sgpio_handle *xsgh)
{
	if (xsgh) {
		sgpio_fast_mode(xsgh, 0);
		xgs_mq_nwa_close_int(&xsgh->mqi);
		free(xsgh);
	}
}

int xgs_sgpio_read_pin(struct xgs_sgpio_handle *xsgh, int pin, int *data)
{
	int rc = 0;
	int count;
	int idata;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!xsgh) {
		errno = EINVAL;
		return -1;
	}
	if (pin < 0 || pin > 31) {
		errno = EINVAL;
		return -1;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "gpio %d read %d",
			 xsgh->switch_id, pin);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xsgh->mqi);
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

int xgs_sgpio_write_pin(struct xgs_sgpio_handle *xsgh, int pin, int data)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!xsgh) {
		errno = EINVAL;
		goto exit;
	}
	if (pin < 0 || pin > 31) {
		errno = EINVAL;
		return -1;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "gpio %d write %d %d",
			 xsgh->switch_id, pin, data);
	if (count < 0)
		goto exit;
	if ((unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xsgh->mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_sgpio_write_pins(struct xgs_sgpio_handle *xsgh, uint32_t pins, uint32_t data)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!xsgh) {
		errno = EINVAL;
		goto exit;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "gpioblock %d write 0x%x 0x%x",
			 xsgh->switch_id, pins, data);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command_int(out_buffer, in_buffer, &xsgh->mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
