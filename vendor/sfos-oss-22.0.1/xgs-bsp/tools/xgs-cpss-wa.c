/*
 * Copyright Sophos 2023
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

#define RXTRAINWA_DIR "/persistent/rxtrainwa"

void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "  -e <label>     Enable rxtrain WA for the labeled port\n"
	       "  -d <label>     Disable rxtrain WA for the labeled port\n"
	       "  -r             Disables all WA for all ports.\n"
	       "  -p             Boot time probe and enable\n"
	       "  -h             Display this help information.\n"
	       "\n"
	       , program);
}

static int manage_rxtrainwa_dir(void)
{
	int rc = 0;
	char cmd[128];
	struct stat s;

	memset(&s, 0, sizeof(s));
	rc = stat(RXTRAINWA_DIR, &s);
	if (rc == 0) {
		if (S_ISDIR(s.st_mode)) {
			rc = 0;
			goto exit;
		} else {
			unlink(RXTRAINWA_DIR);
		}
	}
	rc = snprintf(cmd, sizeof(cmd), "mkdir -p %s", RXTRAINWA_DIR);
	if (rc < 0 || rc >= (int)sizeof(cmd)) {
		fprintf(stderr, "Error with string truncation\n");
		rc = -1;
		goto exit;
	}
	rc = system(cmd);
	if (rc < 0) {
		fprintf(stderr, "Error with directory creation %s\n", RXTRAINWA_DIR);
		goto exit;
	}
	rc = 0;
exit:
	return rc;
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

static int rxtraindis_cpss(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int enable)
{
	int rc = 0;
	int id;
	char cmd[XGS_NWA_MSG_BUFFER_SIZE];
	char resp[XGS_NWA_MSG_BUFFER_SIZE];

	if (!xph) {
		rc = -1;
		goto exit;
	}
	if (!port) {
		rc = -1;
		goto exit;
	}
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

static int rxtraindis_cpss_wbo(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int count, int enable)
{
	int rc = 0;
	int i;

	rc = rxtraindis_cpss(xph, port, enable);
	if (rc < 0) {
		fprintf(stderr, "Error in rxtraindis_cpss\n");
		goto exit;
	}
	if (count == 2) {
		port->mac_port += 2;
		rc = rxtraindis_cpss(xph, port, enable);
		if (rc < 0) {
			fprintf(stderr, "Error in rxtraindis_cpss\n");
			goto exit;
		}
	}
	if (count == 4) {
		for (i = 0; i < 3; i++) {
			port->mac_port++;
			rc = rxtraindis_cpss(xph, port, enable);
			if (rc < 0) {
				fprintf(stderr, "Error in rxtraindis_cpss\n");
				goto exit;
			}
		}
	}

exit:
	return rc;
}

static int read_phy_port(struct xgs_plt_handle *xph, int phy, struct xgs_plt_port *port, int *count)
{
	int rc = 0;
	int eth = -1;
	int eth2 = -1;
	int eth3 = -1;
	int eth4 = -1;
	int ethN;
	const char *me;
	const char *deth;
	const char *dphy;
	const char *dtype;
	char key[128];
	struct xgs_plt_port port1;
	struct xgs_plt_port portN;

	memset(port, 0, sizeof(struct xgs_plt_port));
	*count = -1;
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	deth = xgs_plt_get(xph, key);
	if (!deth) {
		fprintf(stderr, "Error reading key %s\n", key);
		rc = -1;
		goto exit;
	}
	*count = sscanf(deth, "%i:%i:%i:%i", &eth, &eth2, &eth3, &eth4);
	if (*count != 1 && *count != 2 && *count != 4) {
		fprintf(stderr, "Error with phy%d.eth %s\n", phy, deth);
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, &port1);
	if (rc < 0) {
		fprintf(stderr, "Error reading key %s\n", key);
		goto exit;
	}
	if (*count == 2)
		ethN = eth2;
	if (*count == 4)
		ethN = eth4;
	*port = port1;
	if (*count != 1) {
		snprintf(key, sizeof(key), "%s.eth%d.port", me, ethN);
		rc = xgs_plt_get_port(xph, key, &portN);
		if (rc < 0) {
			fprintf(stderr, "Error reading key %s\n", key);
			goto exit;
		}
		if (port1.mac_port > portN.mac_port)
			*port = portN;
	}
	snprintf(key, sizeof(key), "%s.phy%d.phy", me, phy);
	dphy = xgs_plt_get(xph, key);
	if (dphy) {
		rc = 2;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.type", me, phy);
	dtype = xgs_plt_get(xph, key);
	if (!dtype) {
		fprintf(stderr, "Error reading key %s\n", key);
		rc = -1;
		goto exit;
	}
	if (strcmp(dtype, "SFP+") && strcmp(dtype, "SFP28") &&
	    strcmp(dtype, "QSFP") && strcmp(dtype, "QSFP28")) {
		rc = 2;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int enable_rxtrain_wa(struct xgs_plt_handle *xph, char *label, struct xgs_plt_port *port, int count)
{
	int rc = 0;
	int fd;
	char key[128];

	snprintf(key, sizeof(key), "%s/%s", RXTRAINWA_DIR, label);
	fd = open(key, O_CREAT | O_RDWR, S_IRUSR | S_IWUSR);
	if (fd < 0) {
		fprintf(stderr, "Error in open %s\n", strerror(errno));
		goto exit;
	}
	close(fd);
	rc = rxtraindis_cpss_wbo(xph, port, count, 0);
	if (rc < 0) {
		fprintf(stderr, "Error in rxtraindis_cpss_wbo\n");
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int disable_rxtrain_wa(struct xgs_plt_handle *xph, char *label, struct xgs_plt_port *port, int count)
{
	int rc = 0;
	char key[128];

	snprintf(key, sizeof(key), "%s/%s", RXTRAINWA_DIR, label);
	rc = access(key, F_OK);
	if (rc) {
		fprintf(stderr, "Error rxtrain WA not enabled for %s\n", label);
		rc = -1;
		goto exit;
	}
	unlink(key);
	rc = rxtraindis_cpss_wbo(xph, port, count, 1);
	if (rc < 0) {
		fprintf(stderr, "Error in rxtraindis_cpss_wbo\n");
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int disable_all_rxtrain_wa(struct xgs_plt_handle *xph, int phy_count)
{
	int rc = 0;
	int p;
	int count;
	const char *me;
	const char *label;
	struct xgs_plt_port port;
	char key[128];

	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		rc = read_phy_port(xph, p, &port, &count);
		if (rc < 0) {
			fprintf(stderr, "Error in read_phy_port %s\n", strerror(errno));
			goto exit;
		}
		if (rc == 2)
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.label", me, p);
		label = xgs_plt_get(xph, key);
		if (!label) {
			fprintf(stderr, "Error reading key %s\n", key);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s/%s", RXTRAINWA_DIR, label);
		rc = access(key, F_OK);
		if (rc)
			continue;
		rc = rxtraindis_cpss_wbo(xph, &port, count, 1);
		if (rc < 0) {
			fprintf(stderr, "Error in rxtraindis_cpss_wbo\n");
			goto exit;
		}
		unlink(key);
	}
	rc = 0;
exit:
	return rc;
}

static int boot_probe_rxtrain_wa(struct xgs_plt_handle *xph, int phy_count)
{
	int rc = 0;
	int p;
	int count;
	const char *me;
	const char *label;
	struct xgs_plt_port port;
	char key[128];

	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		rc = read_phy_port(xph, p, &port, &count);
		if (rc < 0) {
			fprintf(stderr, "Error in read_phy_port %s\n", strerror(errno));
			goto exit;
		}
		if (rc == 2)
			continue;
		snprintf(key, sizeof(key), "%s.phy%d.label", me, p);
		label = xgs_plt_get(xph, key);
		if (!label) {
			fprintf(stderr, "Error reading key %s\n", key);
			rc = -1;
			goto exit;
		}
		snprintf(key, sizeof(key), "%s/%s", RXTRAINWA_DIR, label);
		rc = access(key, F_OK);
		if (rc)
			continue;
		rc = rxtraindis_cpss_wbo(xph, &port, count, 0);
		if (rc < 0) {
			fprintf(stderr, "Error in rxtraindis_cpss_wbo\n");
			goto exit;
		}
	}
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	const char *me;
	const char *device1;
	char key[128];
	int phy;
	int phy_count;
	int count;
	struct xgs_plt_port port;
	int eopt = 0;
	int dopt = 0;
	int ropt = 0;
	int popt = 0;
	char *label = NULL;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "probe",        1, NULL, 'p' },
		{ "enable",       1, NULL, 'e' },
		{ "disable",      1, NULL, 'd' },
		{ "reset",        0, NULL, 'r' },
	};

	while ((c = getopt_long(argc, argv, "pe:d:rh", options, &longindex)) != -1) {
		switch (c) {
		case 'p':
			popt = 1;
			break;
		case 'e':
			eopt = 1;
			label = strdup(optarg);
			break;
		case 'd':
			dopt = 1;
			label = strdup(optarg);
			break;
		case 'r':
			ropt = 1;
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

	if ((eopt + dopt + ropt + popt) != 1) {
		fprintf(stderr, "You must have exactly one of -e -d -r or -p\n");
		usage(program);
		rc = -1;
		goto exit;
	}
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device1", me);
	device1 = xgs_plt_get(xph, key);
	if (!device1) {
		fprintf(stderr, "Error reading key %s\n", key);
		rc = -1;
		goto exit;
	}
	if (strcmp(device1, "98DX8524")) {
		printf("Not a rxtrain CPSS platform\n");
		rc = 0;
		if (eopt || dopt)
			rc = -1;
		goto exit;
	}
	rc = manage_rxtrainwa_dir();
	if (rc < 0)
		goto exit;
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting phy count. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (eopt || dopt) {
		rc = xgs_plt_find_phy_from_label(xph, label, &phy);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", label, strerror(errno));
			rc = -1;
			goto exit;
		}
		if (phy < 0 || phy >= phy_count) {
			fprintf(stderr, "Invalid phy number %d must be 0-%d\n", phy, phy_count - 1);
			rc = -1;
			goto exit;
		}
		rc = read_phy_port(xph, phy, &port, &count);
		if (rc < 0) {
			fprintf(stderr, "Error with read_phy_port\n");
			rc = -1;
			goto exit;
		}
		if (rc == 2) {
			fprintf(stderr, "Error port %s does not support the rxtrain WA.\n", label);
			rc = -1;
			goto exit;
		}
	}
	if (eopt) {
		rc = enable_rxtrain_wa(xph, label, &port, count);
		if (rc < 0) {
			fprintf(stderr, "Error with enable_rxtrain_wa\n");
			goto exit;
		}
	}
	if (dopt) {
		rc = disable_rxtrain_wa(xph, label, &port, count);
		if (rc < 0) {
			fprintf(stderr, "Error with disable_rxtrain_wa\n");
			goto exit;
		}
	}
	if (ropt) {
		rc = disable_all_rxtrain_wa(xph, phy_count);
		if (rc < 0) {
			fprintf(stderr, "Error with disable_all_rxtrain_wa\n");
			goto exit;
		}
	}
	if (popt) {
		rc = boot_probe_rxtrain_wa(xph, phy_count);
		if (rc < 0) {
			fprintf(stderr, "Error with boot_probe_rxtrain_wa\n");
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
