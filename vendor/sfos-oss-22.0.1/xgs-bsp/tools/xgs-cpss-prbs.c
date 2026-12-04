/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <getopt.h>

#include "xgs_platform.h"
#include "xgs_mq.h"

#define SOC_SERDES_PRBS         "/sys/kernel/debug/octeontx2_serdes/prbs"
#define SOC_QLM_OFFSET_96       5
#define SOC_QLM_OFFSET_98       9

int soc_qlm_offset = SOC_QLM_OFFSET_96;

void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "  -p <phy>       Specify the port by phyN to operate on\n"
	       "  -l <label>     Specify the port by label to operate on\n"
	       "  -b <bp>.<port> Specify the backplane port to operate on\n"
	       "  -o             Operate on PHY host side\n"
	       "  -n             Operate on PHY line side\n"
	       "  -i             Init for PRBS\n"
	       "  -r             Read PRBS error counter\n"
	       "  -d             Deinit for PRBS\n"
	       "  -j             Inject error\n"
	       "  -g             Get Tx Config for 25G SERDES\n"
	       "  -s <file>      Set Tx Config for 25G SERDES\n"
	       "  -t             Force RxTrain for 25G SERDES\n"
	       "  -x on|off      Enable or Disabe RxTrain for 2U SERDES\n"
	       "  -h             Display this help information.\n"
	       "\n"
	       "SoC ports do not clear the counter on read. Switch ports clear the counter on\n"
	       "read. SoC ports do not support error injection.\n"
	       , program);
}

static int get_device_id(struct xgs_plt_handle *xph, int device, int *id)
{
	int rc = 0;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device%d.id", me, device);
	rc = xgs_plt_get_int(xph, key, id);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

const int *set_ecport(int eth_count)
{
	static const int ec1port[4] = { 0, 0, 0, 0 };
	static const int ec2port[4] = { 0, 0, 2, 2 };
	static const int ec4port[4] = { 0, 1, 2, 3 };
	const int *ecport = ec1port;

	if (eth_count == 2)
		ecport = ec2port;
	if (eth_count == 4)
		ecport = ec4port;

	return ecport;
}

const int *set_eclane(int eth_count)
{
	static const int ec1lane[4] = { 0, 1, 2, 3 };
	static const int ec2lane[4] = { 0, 1, 0, 1 };
	static const int ec4lane[4] = { 0, 0, 0, 0 };
	const int *eclane = ec1lane;

	if (eth_count == 2)
		eclane = ec2lane;
	if (eth_count == 4)
		eclane = ec4lane;

	return eclane;
}

static int init_cpss_prbs(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d transmitmode 9", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d testenable 1", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d countercor 1", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int deinit_cpss_prbs(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d countercor 0", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d testenable 0", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int print_cpss_prbs_errors(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];
	long errors;
	int locked;
	int count;

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d status", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
		count = sscanf(resp, "OK %d %ld", &locked, &errors);
		if (count != 2) {
			fprintf(stderr, "error decoding response |%s|\n", resp);
			rc = -1;
			goto exit;
		}
		printf("lane %d errors %ld\n", lane, errors);
	}
	rc = 0;
exit:
	return rc;
}

static int inject_cpss_prbs(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d inject", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int gettxconfig_cpss(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d gettxconfig", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
		printf("%s\n", &resp[3]);
	}
	rc = 0;
exit:
	return rc;
}

static int settxconfig_cpss(struct xgs_plt_handle *xph, struct xgs_plt_port *port,
			    int lanes, int eth_count, const char *txconfig_file)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];
	FILE *f = NULL;
	char buf[256];
	char *b;

	f = fopen(txconfig_file, "r");
	if (!f) {
		fprintf(stderr, "Error opening file %s\n", txconfig_file);
		rc = -1;
		goto exit;
	}

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		b = fgets(buf, sizeof(buf), f);
		if (!b) {
			fprintf(stderr, "Error reading file %s\n", txconfig_file);
			rc = -1;
			goto exit;
		}
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d settxconfig %s", id, port->mac_port + ecport[lane], eclane[lane], b);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
	}
	rc = 0;
exit:
	if (f)
		fclose(f);
	return rc;
}

static int rxtrain_cpss(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int lanes, int eth_count)
{
	int rc = 0;
	int id;
	int lane;
	const int *ecport = set_ecport(eth_count);
	const int *eclane = set_eclane(eth_count);
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	for (lane = 0; lane < lanes; lane++) {
		resp[0] = 0;
		snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d rxtrain", id, port->mac_port + ecport[lane], eclane[lane]);
		rc = xgs_mq_do_nwa_command(cmd, resp, 0);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int rxtraindis_cpss(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int enable)
{
	int rc = 0;
	int id;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	rc = get_device_id(xph, port->device, &id);
	if (rc < 0)
		goto exit;
	resp[0] = 0;
	snprintf(cmd, sizeof(cmd), "cpssprbs %d %d %d rxtraindis %d", id, port->mac_port, 0, enable);
	rc = xgs_mq_do_nwa_command(cmd, resp, 0);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int do_soc_command(char *cmd)
{
	int rc = 0;
	int fd = -1;
	int len;
	ssize_t wl;

	fd = open(SOC_SERDES_PRBS, O_WRONLY);
	if (fd < 0) {
		fprintf(stderr, "Error opening %s %s\n", SOC_SERDES_PRBS, strerror(errno));
		rc = -1;
		goto exit;
	}
	len = strlen(cmd);
	wl = write(fd, cmd, len);
	if (wl != len) {
		fprintf(stderr, "Error writing %s %s\n", SOC_SERDES_PRBS, strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = 0;
exit:
	if (fd > 01)
		close(fd);
	return rc;
}

static int get_soc_resp(char *resp)
{
	int rc = 0;
	int fd = -1;
	ssize_t rl = XGS_NWA_MAX_MSG_SIZE;

	fd = open(SOC_SERDES_PRBS, O_RDONLY);
	if (fd < 0) {
		fprintf(stderr, "Error opening %s %s\n", SOC_SERDES_PRBS, strerror(errno));
		rc = -1;
		goto exit;
	}
	rl = read(fd, resp, rl);
	if (rl < 0) {
		fprintf(stderr, "Error reading %s %s\n", SOC_SERDES_PRBS, strerror(errno));
		rc = -1;
		goto exit;
	}
	resp[rl] = 0;
	rc = 0;
exit:
	if (fd > 01)
		close(fd);
	return rc;
}

static int init_soc_prbs(struct xgs_plt_port *port, int lanes, int init)
{
	int rc = 0;
	int qlm;
	int qlml;
	int lane;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];

	qlm = soc_qlm_offset + (port->mac_port >> 2);
	for (lane = 0; lane < lanes; lane++) {
		qlml = (port->mac_port + lane) & 3;
		if (init)
			snprintf(cmd, sizeof(cmd), "%d %d start 31", qlm, qlml);
		else
			snprintf(cmd, sizeof(cmd), "%d %d stop", qlm, qlml);
		rc = do_soc_command(cmd);
		if (rc < 0) {
			fprintf(stderr, "Error with do_soc_command |%s|\n", cmd);
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

static int print_soc_prbs_errors(struct xgs_plt_port *port, int lanes)
{
	int rc = 0;
	int qlm;
	int qlml;
	int rqlm;
	int rqlml;
	int time;
	int lane;
	int count;
	long errors;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	qlm = soc_qlm_offset + (port->mac_port >> 2);
	for (lane = 0; lane < lanes; lane++) {
		qlml = (port->mac_port + lane) & 3;
		snprintf(cmd, sizeof(cmd), "%d %d", qlm, qlml);
		rc = do_soc_command(cmd);
		if (rc < 0) {
			fprintf(stderr, "Error with do_soc_command |%s|\n", cmd);
			goto exit;
		}
		rc = get_soc_resp(resp);
		if (rc < 0) {
			fprintf(stderr, "Error with get_soc_resp\n");
			goto exit;
		}
		count = sscanf(resp, "Time: %d seconds QLM%d.Lane%d: errors: %ld", &time, &rqlm, &rqlml, &errors);
		if (count != 4) {
			fprintf(stderr, "Error decoding response |%s|\n", resp);
			rc = -1;
			goto exit;
		}
		if (qlm != rqlm || qlml != rqlml) {
			fprintf(stderr, "Error decoded values don't match qlm %d lane %d |%s|\n", qlm, qlml, resp);
			rc = -1;
			goto exit;
		}
		printf("lane %d errors %ld\n", lane, errors);
	}
	rc = 0;
exit:
	return rc;
}

static int read_phy_port(struct xgs_plt_handle *xph, int phy, struct xgs_plt_port *port, int *lanes, int *eth_count)
{
	int rc = 0;
	int eth;
	int eth1;
	int eth2;
	int eth3;
	struct xgs_plt_port port3;
	const char *me;
	const char *deth;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	deth = xgs_plt_get(xph, key);
	if (!deth) {
		fprintf(stderr, "Error reading key %s\n", key);
		rc = -1;
		goto exit;
	}
	*eth_count = sscanf(deth, "%i:%i:%i:%i", &eth, &eth1, &eth2, &eth3);
	snprintf(key, sizeof(key), "%s.phy%d.lanes", me, phy);
	rc = xgs_plt_get_int(xph, key, lanes);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, port);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	if (*eth_count == 4) {
		snprintf(key, sizeof(key), "%s.eth%d.port", me, eth3);
		rc = xgs_plt_get_port(xph, key, &port3);
		if (rc < 0) {
			fprintf(stderr, "Error reading key %s\n", key);
			goto exit;
		}
		if (port3.mac_port < port->mac_port)
			*port = port3;
	}
	rc = 0;
exit:
	return rc;
}

static int init_phy_prbs(struct xgs_plt_port *port, int host_opt, int init)
{
	int rc = 0;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];
	char host_or_line;

	host_or_line = 'L';
	if (host_opt)
		host_or_line = 'H';

	resp[0] = 0;
	if (init)
		snprintf(cmd, sizeof(cmd), "phyprbs %d %d %c E", port->device, port->mac_port, host_or_line);
	else
		snprintf(cmd, sizeof(cmd), "phyprbs %d %d %c D", port->device, port->mac_port, host_or_line);
	rc = xgs_mq_do_nwa_command(cmd, resp, 0);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int print_phy_prbs_errors(struct xgs_plt_port *port, int host_opt)
{
	int rc = 0;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];
	char host_or_line;
	int count;
	long errors;

	host_or_line = 'L';
	if (host_opt)
		host_or_line = 'H';

	resp[0] = 0;
	snprintf(cmd, sizeof(cmd), "phyprbs %d %d %c R", port->device, port->mac_port, host_or_line);
	rc = xgs_mq_do_nwa_command(cmd, resp, 0);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
		goto exit;
	}
	count = sscanf(resp, "OK %ld", &errors);
	if (count != 1) {
		fprintf(stderr, "error decoding response |%s|\n", resp);
		rc = -1;
		goto exit;
	}
		printf("errors %ld\n", errors);
	rc = 0;
exit:
	return rc;
}

static int inject_phy_prbs(struct xgs_plt_port *port, int host_opt)
{
	int rc = 0;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];
	char host_or_line;

	host_or_line = 'L';
	if (host_opt)
		host_or_line = 'H';

	resp[0] = 0;
	snprintf(cmd, sizeof(cmd), "phyprbs %d %d %c I", port->device, port->mac_port, host_or_line);
	rc = xgs_mq_do_nwa_command(cmd, resp, 0);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_mq_do_nwa_command |%s| |%s|\n", cmd, resp);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int read_bp_port(struct xgs_plt_handle *xph, int bp, int bp_port, struct xgs_plt_port *port, int *lanes)
{
	int rc = 0;
	const char *me;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.bp%d.lanes", me, bp);
	rc = xgs_plt_get_int(xph, key, lanes);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.bp%d.port%d", me, bp, bp_port);
	rc = xgs_plt_get_port(xph, key, port);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int init_soc_qlm_offfset(struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *device0;

	device0 = xgs_plt_get(xph, "npu0.device0");
	if (!device0) {
		rc = -1;
		errno = ENODEV;
		goto exit;
	}
	if (!strncmp(device0, "CN98", 4))
		soc_qlm_offset = SOC_QLM_OFFSET_98;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	int phy;
	int bp;
	int bp_port;
	int phy_count;
	int count;
	int eth_count = 1;
	struct xgs_plt_port port;
	int lanes;
	int lopt = 0;
	int popt = 0;
	int bopt = 0;
	int iopt = 0;
	int ropt = 0;
	int dopt = 0;
	int jopt = 0;
	int oopt = 0;
	int nopt = 0;
	int gopt = 0;
	int sopt = 0;
	int topt = 0;
	int xopt = 0;
	int rxtraindis = -1;
	char *label = NULL;
	int c;
	int longindex;
	const char *program = argv[0];
	const char *txconfig_file = NULL;
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "phy",          1, NULL, 'p' },
		{ "label",        1, NULL, 'l' },
		{ "bp",           1, NULL, 'b' },
		{ "init",         0, NULL, 'i' },
		{ "read",         0, NULL, 'r' },
		{ "deinit",       0, NULL, 'd' },
		{ "inject",       0, NULL, 'j' },
		{ "phy-host",     0, NULL, 'o' },
		{ "phy-line",     0, NULL, 'n' },
		{ "gettxconfig",  0, NULL, 'g' },
		{ "settxconfig",  1, NULL, 's' },
		{ "rxtrain",      0, NULL, 't' },
		{ "rxtraindis",   1, NULL, 'x' },
	};

	while ((c = getopt_long(argc, argv, "p:l:b:irdjongs:tx:h", options, &longindex)) != -1) {
		switch (c) {
		case 'p':
			popt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 'l':
			lopt = 1;
			label = strdup(optarg);
			break;
		case 'b':
			bopt = 1;
			count = sscanf(optarg, "%i.%i", &bp, &bp_port);
			if (count != 2) {
				fprintf(stderr, "Error parsing back plane entry %s\n", optarg);
				rc = -1;
				goto exit;
			}
			break;
		case 'i':
			iopt = 1;
			break;
		case 'r':
			ropt = 1;
			break;
		case 'd':
			dopt = 1;
			break;
		case 'j':
			jopt = 1;
			break;
		case 'o':
			oopt = 1;
			break;
		case 'n':
			nopt = 1;
			break;
		case 'g':
			gopt = 1;
			break;
		case 's':
			txconfig_file = optarg;
			sopt = 1;
			break;
		case 't':
			topt = 1;
			break;
		case 'x':
			xopt = 1;
			if (strcasecmp(optarg, "on")) {
				rxtraindis = 1;
			} else if (strcasecmp(optarg, "off")) {
				rxtraindis = 0;
			} else {
				fprintf(stderr, "Value for -x must be ON or OFF\n");
				rc = -1;
				goto exit;
			}
			break;
		case 'h':
			usage(program);
			rc = 0;
			goto exit;
		default:
			usage(program);
			rc = -1;
			goto exit;
		}
	}

	if ((popt + lopt + bopt) != 1) {
		fprintf(stderr, "You must have exactly one of -p -l or -b\n");
		usage(program);
		rc = -1;
		goto exit;
	}
	if ((iopt + ropt + dopt + jopt + gopt + sopt + topt + xopt) != 1) {
		fprintf(stderr, "You must have exactly one of -i -r -d -j -g -s -x or -t\n");
		usage(program);
		rc = -1;
		goto exit;
	}
	if ((oopt + nopt + bopt) > 1) {
		fprintf(stderr, "You must have no more than one of -o -n or -b\n");
		usage(program);
		rc = -1;
		goto exit;
	}
	if ((gopt || sopt || topt) &&
	    (oopt || nopt || xopt)) {
		fprintf(stderr, "You cannot use -o or -n with -g -s -x or -t\n");
		rc = -1;
		goto exit;
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = init_soc_qlm_offfset(xph);
	if (rc < 0) {
		fprintf(stderr, "Error with init_soc_qlm_offfset. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (lopt) {
		rc = xgs_plt_find_phy_from_label(xph, label, &phy);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", label, strerror(errno));
			rc = -1;
			goto exit;
		}
	}
	if (lopt || popt) {
		phy_count = xgs_plt_get_phy_count(xph);
		if (phy_count < 0) {
			fprintf(stderr, "Error getting phy count. %s.\n", strerror(errno));
			rc = -1;
			goto exit;
		}
		if (phy < 0 || phy >= phy_count) {
			fprintf(stderr, "Invalid phy number %d must be 0-%d\n", phy, phy_count - 1);
			rc = -1;
			goto exit;
		}
		rc = read_phy_port(xph, phy, &port, &lanes, &eth_count);
		if (rc < 0) {
			fprintf(stderr, "Error with read_phy_port\n");
			rc = -1;
			goto exit;
		}
	}
	if (bopt) {
		rc = read_bp_port(xph, bp, bp_port, &port, &lanes);
		if (rc < 0) {
			fprintf(stderr, "Error with read_bp_port\n");
			goto exit;
		}
	}
	if (iopt) {
		if (oopt || nopt) {
			rc = init_phy_prbs(&port, oopt, 1);
			if (rc < 0) {
				fprintf(stderr, "Error with init_phy_prbs\n");
				goto exit;
			}
		} else if (port.device) {
			rc = init_cpss_prbs(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with init_cpss_prbs\n");
				goto exit;
			}
		} else {
			rc = init_soc_prbs(&port, lanes, 1);
			if (rc < 0) {
				fprintf(stderr, "Error with init_soc_prbs\n");
				goto exit;
			}
		}
	}
	if (dopt) {
		if (oopt || nopt) {
			rc = init_phy_prbs(&port, oopt, 0);
			if (rc < 0) {
				fprintf(stderr, "Error with deinit_phy_prbs\n");
				goto exit;
			}
		} else if (port.device) {
			rc = deinit_cpss_prbs(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with deinit_cpss_prbs\n");
				goto exit;
			}
		} else {
			rc = init_soc_prbs(&port, lanes, 0);
			if (rc < 0) {
				fprintf(stderr, "Error with deinit_soc_prbs\n");
				goto exit;
			}
		}
	}
	if (ropt) {
		if (oopt || nopt) {
			rc = print_phy_prbs_errors(&port, oopt);
			if (rc < 0) {
				fprintf(stderr, "Error with print_phy_prbs_errors\n");
				goto exit;
			}
		} else if (port.device) {
			rc = print_cpss_prbs_errors(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with print_cpss_prbs_errors\n");
				goto exit;
			}
		} else {
			rc = print_soc_prbs_errors(&port, lanes);
			if (rc < 0) {
				fprintf(stderr, "Error with print_soc_prbs_errors\n");
				goto exit;
			}
		}
	}
	if (jopt) {
		if (oopt || nopt) {
			rc = inject_phy_prbs(&port, oopt);
			if (rc < 0) {
				fprintf(stderr, "Error with inject_phy_prbs\n");
				goto exit;
			}
		} else if (port.device) {
			rc = inject_cpss_prbs(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with inject_cpss_prbs_errors\n");
				goto exit;
			}
		} else {
			fprintf(stderr, "SoC ports are not supported\n");
			rc = -1;
			goto exit;
		}
	}
	if (gopt) {
		if (port.device) {
			rc = gettxconfig_cpss(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with gettxconfig_cpss\n");
				goto exit;
			}
		} else {
			fprintf(stderr, "You cannot use -g -s or -t with SoC ports\n");
			rc = -1;
			goto exit;
		}
	}
	if (sopt) {
		if (port.device) {
			rc = settxconfig_cpss(xph, &port, lanes, eth_count, txconfig_file);
			if (rc < 0) {
				fprintf(stderr, "Error with settxconfig_cpss\n");
				goto exit;
			}
		} else {
			fprintf(stderr, "You cannot use -g -s or -t with SoC ports\n");
			rc = -1;
			goto exit;
		}
	}
	if (topt) {
		if (port.device) {
			rc = rxtrain_cpss(xph, &port, lanes, eth_count);
			if (rc < 0) {
				fprintf(stderr, "Error with rxtrain_cpss\n");
				goto exit;
			}
		} else {
			fprintf(stderr, "You cannot use -g -s or -t with SoC ports\n");
			rc = -1;
			goto exit;
		}
	}
	if (xopt) {
		if (port.device) {
			rc = rxtraindis_cpss(xph, &port, rxtraindis);
			if (rc < 0) {
				fprintf(stderr, "Error with rxtraindis_cpss\n");
				goto exit;
			}
		} else {
			fprintf(stderr, "You cannot use -x with SoC ports\n");
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
exit:
	if (label)
		free(label);
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
