/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <inttypes.h>
#include <unistd.h>
#include <mqueue.h>
#include <errno.h>
#include <string.h>

#include "xgs_cpss_fec.h"
#include "xgs_mq.h"

static int fetch_cpss_fec(int switch_id, int phys_id, const char *type, uint32_t *corrected, uint32_t *uncorrected)
{
	int rc = 0;
	int count;
	uint32_t dummy1;
	uint32_t dummy2;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!type || !corrected || !uncorrected) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (strcmp(type, "RS") && strcmp(type, "FC")) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "cpssfec %d %d %s", switch_id, phys_id, type);
	if (count < 0) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if ((unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}

	rc = xgs_mq_do_nwa_command(out_buffer, in_buffer, 0);
	if (rc < 0)
		goto exit;
	if (!strcmp(type, "FC")) {
		count = sscanf(in_buffer, "OK %" SCNu32 " %" SCNu32 " %" SCNu32 " %" SCNu32, &dummy1, &dummy2, corrected, uncorrected);
		if (count != 4) {
			rc = -1;
			errno = EINVAL;
			goto exit;
		}
	} else {
		count = sscanf(in_buffer, "OK %" SCNu32 " %" SCNu32, corrected, uncorrected);
		if (count != 2) {
			rc = -1;
			errno = EINVAL;
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

int xgs_cpss_fec_read(struct xgs_plt_handle *xph, int device_num, int phys_id, const char *type, uint32_t *corrected, uint32_t *uncorrected)
{
	int rc = 0;
	const char *me;
	const char *dbid;
	int switch_id;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device%d.id", me, device_num);
	dbid = xgs_plt_get(xph, key);
	if (!dbid) {
		rc = -1;
		goto exit;
	}
	switch_id = strtol(dbid, NULL, 0);
	rc = fetch_cpss_fec(switch_id, phys_id, type, corrected, uncorrected);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
