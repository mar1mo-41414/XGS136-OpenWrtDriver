/**
 * @file xgs_mq.h
 *
 * This is an API to simplify the POSIZ message queue uses in the
 * other API functions.
 */

#ifndef __XGS_MQ_H__
#define __XGS_MQ_H__

#include <mqueue.h>

struct xgs_mq_int {
	char queue_name[64];
	mqd_t nwa_qd_server;
	mqd_t nwa_qd_client;
};

#define XGS_NWA_MAX_MSG_SIZE	256
#define XGS_NWA_MSG_BUFFER_SIZE	(XGS_NWA_MAX_MSG_SIZE + 10)

int xgs_mq_nwa_open_int(struct xgs_mq_int *mqi, int seq);
void xgs_mq_nwa_close_int(struct xgs_mq_int *mqi);
int xgs_mq_do_nwa_command_int(char *cmd, char *resp, struct xgs_mq_int *mqi);
int xgs_mq_do_nwa_command(char *cmd, char *resp, int seq);

#endif
