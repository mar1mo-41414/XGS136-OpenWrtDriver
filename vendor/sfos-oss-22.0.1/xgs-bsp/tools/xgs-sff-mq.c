/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <getopt.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <mqueue.h>

#include "xgs_platform.h"
#include "xgs_sff.h"

#define BIT(bit) (1 << (bit))
#define SET_TX_DISABLE    BIT(XGS_SFF_TX_DISABLE)
#define SET_RATE_SELECT_0 BIT(XGS_SFF_RATE_SELECT_0)
#define SET_RATE_SELECT_1 BIT(XGS_SFF_RATE_SELECT_1)
#define SET_LP_MODE       BIT(XGS_SFF_LP_MODE)

void usage(const char *program)
{
	printf("Usage %s\n"
	       "\n"
	       "  -p n         Work on phyn.\n"
	       "  -d n         Set tx_disable to n.\n"
	       "  -0 n         Set rate_select_0 to n.\n"
	       "  -1 n         Set rate_select_1 to n.\n"
	       "  -l n         Set lp_mode to n.\n"
	       "  -i n         Set redriver index n.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int set_sff_pins(int phy, int mask, int set)
{
	int rc = 0;
	int count;
	char buffer[XGS_SFF_MAX_MSG_SIZE];
	mqd_t qd_server = -1;

	count = snprintf(buffer, sizeof(buffer), "sffset %d 0x%x 0x%x", phy, mask, set);
	if ((unsigned int)count >= sizeof(buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	qd_server = mq_open(XGS_SFF_MSG_Q_NAME, O_WRONLY);
	if (qd_server == -1) {
		rc = -1;
		goto exit;
	}
	rc = mq_send(qd_server, buffer, count + 1, 0);
	if (rc < 0)
		goto exit;

exit:
		if (qd_server > -1)
			mq_close(qd_server);
	return rc;
}

static int set_sff_rd(int phy, int index)
{
	int rc = 0;
	int count;
	char buffer[XGS_SFF_MAX_MSG_SIZE];
	mqd_t qd_server = -1;

	count = snprintf(buffer, sizeof(buffer), "sffsetrd %d %d 1", phy, index);
	if ((unsigned int)count >= sizeof(buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	qd_server = mq_open(XGS_SFF_MSG_Q_NAME, O_WRONLY);
	if (qd_server == -1) {
		rc = -1;
		goto exit;
	}
	rc = mq_send(qd_server, buffer, count + 1, 0);
	if (rc < 0)
		goto exit;

exit:
		if (qd_server > -1)
			mq_close(qd_server);
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	int c;
	int longindex;
	int phy;
	int phy_opt = 0;
	int set = 0;
	int mask = 0;
	int index = 0;
	int val;
	int index_opt = 0;
	struct option options[] = {
		{ "help",          0, NULL, 'h' },
		{ "phy",           1, NULL, 'p' },
		{ "tx_disable",    1, NULL, 'd' },
		{ "rate_select_0", 1, NULL, '0' },
		{ "rate_select_1", 1, NULL, '1' },
		{ "lp_mode",       1, NULL, 'l' },
		{ "rd_index",      1, NULL, 'i' },
	};

	while ((c = getopt_long(argc, argv, "d:0:1:l:p:i:h", options, &longindex)) != -1) {
		switch (c) {
		case 'p':
			phy_opt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 'd':
			mask |= SET_TX_DISABLE;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_TX_DISABLE;
			break;
		case '0':
			mask |= SET_RATE_SELECT_0;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_RATE_SELECT_0;
			break;
		case '1':
			mask |= SET_RATE_SELECT_1;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_RATE_SELECT_1;
			break;
		case 'l':
			mask |= SET_LP_MODE;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_LP_MODE;
			break;
		case 'i':
			index_opt = 1;
			index = strtol(optarg, NULL, 0);
			break;
		case 'h':
			usage(argv[0]);
			goto exit;
		default:
			usage(argv[0]);
			goto error_exit;
		}
	}
	if (!phy_opt) {
		fprintf(stderr, "Error you must specify a phy -p.\n");
		goto error_exit;
	}

	if (phy_opt && mask) {
		rc = set_sff_pins(phy, mask, set);
		if (rc < 0) {
			fprintf(stderr, "Error with sff set pins for phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	if (phy_opt && index_opt) {
		rc = set_sff_rd(phy, index);
		if (rc < 0) {
			fprintf(stderr, "Error with sff set index for phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	fprintf(stderr, "Error with nothing to do\n");
error_exit:
	exit(EXIT_FAILURE);
exit:

	exit(EXIT_SUCCESS);
}
