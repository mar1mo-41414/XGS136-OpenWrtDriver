/*
 * Copyright 2021 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <mqueue.h>

#include "xgs_mq.h"

#define NWA_SERVER_QUEUE_NAME   "/nwa-server"
#define NWA_CLIENT_QUEUE_NAME   "/nwa-client-%d-%d"
#define NWA_QUEUE_PERMISSIONS	0660
#define NWA_MAX_MESSAGES	10

int xgs_mq_nwa_open_int(struct xgs_mq_int *mqi, int seq)
{
	int rc = 0;
	struct mq_attr attr;

	if (!mqi) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	mqi->nwa_qd_client = -1;
	mqi->nwa_qd_server = -1;

	snprintf(mqi->queue_name, sizeof(mqi->queue_name), NWA_CLIENT_QUEUE_NAME, getpid(), seq);
	attr.mq_flags = 0;
	attr.mq_maxmsg = NWA_MAX_MESSAGES;
	attr.mq_msgsize = XGS_NWA_MAX_MSG_SIZE;
	attr.mq_curmsgs = 0;
	mqi->nwa_qd_client = mq_open(mqi->queue_name, O_RDONLY | O_CREAT, NWA_QUEUE_PERMISSIONS, &attr);
	if (mqi->nwa_qd_client == -1) {
		rc = -1;
		goto exit;
	}
	mqi->nwa_qd_server = mq_open(NWA_SERVER_QUEUE_NAME, O_WRONLY);
	if (mqi->nwa_qd_server == -1) {
		rc = -1;
		goto exit;
	}

exit:
	return rc;
}

void xgs_mq_nwa_close_int(struct xgs_mq_int *mqi)
{
	if (!mqi)
		goto exit;
	if (mqi->nwa_qd_client > -1) {
		mq_close(mqi->nwa_qd_client);
		mq_unlink(mqi->queue_name);
		mqi->nwa_qd_client = -1;
	}
	if (mqi->nwa_qd_server > -1) {
		mq_close(mqi->nwa_qd_server);
		mqi->nwa_qd_server = -1;
	}
exit:
	return;
}

int xgs_mq_do_nwa_command_int(char *cmd, char *resp, struct xgs_mq_int *mqi)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	if (!mqi) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	count = snprintf(out_buffer, sizeof(out_buffer), "%s %s", mqi->queue_name, cmd);
	if (count < 0 || (unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = mq_send(mqi->nwa_qd_server, out_buffer, count + 1, 0);
	if (rc < 0)
		goto exit;
	rc = mq_receive(mqi->nwa_qd_client, in_buffer, XGS_NWA_MSG_BUFFER_SIZE, NULL);
	if (rc < 0)
		goto exit;
	if (in_buffer[0] == 'F') {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	snprintf(resp, XGS_NWA_MSG_BUFFER_SIZE, "%s", in_buffer);
	rc = 0;
exit:
	return rc;
}

int xgs_mq_do_nwa_command(char *cmd, char *resp, int seq)
{
	int rc = 0;
	struct xgs_mq_int mqi;

	mqi.nwa_qd_client = -1;
	mqi.nwa_qd_server = -1;

	if (!cmd || !resp) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}

	rc = xgs_mq_nwa_open_int(&mqi, seq);
	if (rc < 0)
		goto exit;
	rc = xgs_mq_do_nwa_command_int(cmd, resp, &mqi);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	xgs_mq_nwa_close_int(&mqi);

	return rc;
}

int xgs_mdio_wait_for_switch_bus_ready(int timeout)
{
	int rc = 0;
	struct xgs_mq_int mqi;
	struct mq_attr attr;
	int count;
	int use_timeout;
	char buffer[XGS_NWA_MSG_BUFFER_SIZE];

	mqi.nwa_qd_client = -1;
	mqi.nwa_qd_server = -1;

	use_timeout = 0;
	if (timeout > 0)
		use_timeout = 1;
	snprintf(mqi.queue_name, sizeof(mqi.queue_name), NWA_CLIENT_QUEUE_NAME, getpid(), 1);
	attr.mq_flags = 0;
	attr.mq_maxmsg = NWA_MAX_MESSAGES;
	attr.mq_msgsize = XGS_NWA_MAX_MSG_SIZE;
	attr.mq_curmsgs = 0;
	mqi.nwa_qd_client = mq_open(mqi.queue_name, O_RDONLY | O_CREAT | O_NONBLOCK, NWA_QUEUE_PERMISSIONS, &attr);
	if (mqi.nwa_qd_client == -1) {
		rc = -1;
		goto exit;
	}
	/* keep trying to open the message queue until we success or fail with a queue present */
	mqi.nwa_qd_server = -1;
	while (mqi.nwa_qd_server == -1) {
		if (use_timeout) {
			timeout--;
			if (timeout < 0) {
				errno = ETIME;
				rc = -1;
				goto exit;
			}
		}
		mqi.nwa_qd_server = mq_open(NWA_SERVER_QUEUE_NAME, O_WRONLY);
		if (mqi.nwa_qd_server == -1 && errno != ENOENT) {
			rc = -1;
			goto exit;
		}
		sleep(1);
	}

	count = snprintf(buffer, sizeof(buffer), "%s test", mqi.queue_name);
	rc = mq_send(mqi.nwa_qd_server, buffer, count + 1, 0);
	if (rc < 0)
		goto exit;
	rc = -1;
	errno = EAGAIN;
	while (rc == -1 && errno == EAGAIN) {
		if (use_timeout) {
			timeout--;
			if (timeout < 0) {
				errno = ETIME;
				rc = -1;
				goto exit;
			}
		}
		rc = mq_receive(mqi.nwa_qd_client, buffer, XGS_NWA_MSG_BUFFER_SIZE, NULL);
		if (rc < 0 && errno != EAGAIN)
			goto exit;
		sleep(1);
	}
	rc = 0;
exit:
	xgs_mq_nwa_close_int(&mqi);

	return rc;
}
