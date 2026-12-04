/*
 * Copyright 2024 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <ctype.h>
#include <getopt.h>

#include "xgs_platform.h"

#define XGS_FW_DIR "/opt/sophos/npu-fw"
char *cux3610_fw_dir;
#define CUX3610_VERSION_LENGTH (26)
static int grand_ridge;
static char *xgsssh = "xgs-ssh.sh \"";
static char *xgsssh2 = "\"";
static char *usessh;
static char *usessh2;

static void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Options:\n"
	       "  -f           Force updates.\n"
	       "  -r           Print running version.\n"
	       "  -l           Print file version.\n"
	       "  -h           Display this help information.\n"
	       "\n"
	       "****    ****\n"
	       " Updating firmware on a CUX3610 PHY will disrupt traffic on the\n"
	       " CUX3610 port and should be done during a scheduled outage.\n"
	       "\n"
	       "Returns 0 for no update\n"
	       "        1 for error\n"
	       "        2 for successful update and reboot needed.\n"
	       , program);
}

static int get_running_cux3610_version(int bus, int addr, char *cux3610_version)
{
	int rc = 0;
	char cmd[128];
	char version[256];
	char *rcs;
	FILE *f = NULL;

	snprintf(cmd, sizeof(cmd), "%smvl3610flash -b %d -d %d -v%s", usessh, bus, addr, usessh2);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	version[26] = 0;
	strcpy(cux3610_version, version + 16);
exit:
	if (f)
		pclose(f);
	return rc;
}

static int get_firmware_file_cux3610_version(char *cux3610_version, const char *AMDA, int *generic)
{
	int rc = 0;
	char cmd[256];
	char version[256];
	char *rcs;
	FILE *f = NULL;

	*generic = 0;
	snprintf(cmd, sizeof(cmd), "cd %s; ls cux3610_%s_0x*.hdr 2>&1", cux3610_fw_dir, AMDA);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	pclose(f);
	f = NULL;
	if (rcs) {
		if (version[0] == 'c' && version[1] == 'u' && version[2] == 'x') {
			version[32] = 0;
			strcpy(cux3610_version, version + 22);
			goto exit;
		}
	}
	*generic = 1;
	snprintf(cmd, sizeof(cmd), "cd %s; ls cux3610_0x*.hdr", cux3610_fw_dir);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	version[18] = 0;
	strcpy(cux3610_version, version + 8);
exit:
	if (f)
		pclose(f);
	return rc;
}

static int get_next_cux3610(struct xgs_plt_handle *xph, int *phy, int *bus, int *addr, int *mod)
{
	int rc = 0;
	int count;
	char key[128];
	const char *cux3610;
	const char *mods;
	int phy_count;

	*mod = 0;
	phy_count = xgs_plt_get_phy_count(xph);
	while (*phy < phy_count) {
		snprintf(key, sizeof(key), "npu0.phy%d.MVL3610", *phy);
		cux3610 = xgs_plt_get(xph, key);
		if (!cux3610) {
			(*phy)++;
			continue;
		}
		count = sscanf(cux3610, "mdio45:%i:%i", bus, addr);
		if (count != 2) {
			rc = -1;
			errno = EINVAL;
			goto exit;
		}
		snprintf(key, sizeof(key), "npu0.phy%d.mod", *phy);
		mods = xgs_plt_get(xph, key);
		if (mods)
			*mod = mods[0];
		(*phy)++;
		rc = 1;
		goto exit;
	}
exit:
	return rc;
}

static int update_cux3610(int bus, int addr, char *cux3610_version, const char *AMDA, int generic)
{
	int rc = 0;
	char cux3610filename[256];
	char cmd[350];

	if (generic)
		snprintf(cux3610filename, sizeof(cux3610filename), "cux3610_%s.hdr", cux3610_version);
	else
		snprintf(cux3610filename, sizeof(cux3610filename), "cux3610_%s_%s.hdr", AMDA, cux3610_version);
	printf("\nUpdating CUX3610 PHY at b %d d %d to %s\n", bus, addr, cux3610filename);
	printf("Traffic WILL be disrupted on the CUX3610 port.\n");
	if (grand_ridge)
		snprintf(cmd, sizeof(cmd), "cd %s; cp %s /tmp", cux3610_fw_dir, cux3610filename);
	else
		snprintf(cmd, sizeof(cmd), "cd %s; xgs-scp-to.sh %s", cux3610_fw_dir, cux3610filename);
	rc = system(cmd);
	if (rc < 0)
		goto exit;
	snprintf(cmd, sizeof(cmd), "%smvl3610flash -b %d -d %d -f /tmp/%s%s", usessh, bus, addr, cux3610filename, usessh2);
	rc = system(cmd);
	if (rc != 0) {
		rc = -1;
		goto exit;
	}
exit:
	return rc;
}

static void get_cux3610_fw_dir(void)
{
	char *dir;
	int length;

	if (cux3610_fw_dir) {
		free(cux3610_fw_dir);
		cux3610_fw_dir = NULL;
	}
	dir = getenv("SOPHOS_FW_DIR");
	if (!dir)
		dir = XGS_FW_DIR;
	length = strlen(dir) + strlen("/cux3610") + 1;
	cux3610_fw_dir = malloc(length);
	snprintf(cux3610_fw_dir, length, "%s%s", dir, "/cux3610");
}

static const char *get_amda(struct xgs_plt_handle *xph, int mod)
{
	char key[128];
	const char *me;
	const char *amda;
	const char *baseamda;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.assembly.partno", me);
	baseamda = xgs_plt_get(xph, key);
	if (mod)
		snprintf(key, sizeof(key), "%s.slot%c.assembly.partno", me, mod);
	else
		snprintf(key, sizeof(key), "%s.assembly.partno", me);
	amda = xgs_plt_get(xph, key);
	usessh = xgsssh;
	usessh2 = xgsssh2;
	if (!strncmp(baseamda, "AMDA0004", 8)) {
		grand_ridge = 1;
		usessh = "";
		usessh2 = "";
	}

	return amda;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	char running_cux3610_version[CUX3610_VERSION_LENGTH];
	char file_cux3610_version[CUX3610_VERSION_LENGTH];
	int phy = 0;
	int bus;
	int addr;
	int cont;
	int mod;
	int generic = 0;
	int force_opt = 0;
	int l_opt = 0;
	int r_opt = 0;
	int updates = 0;
	int c;
	int longindex;
	const char *AMDA;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",            0, NULL, 'h' },
		{ "force",           0, NULL, 'f' },
		{ "running-version", 0, NULL, 'r' },
		{ "file-version",    0, NULL, 'l' },
	};

	while ((c = getopt_long(argc, argv, "rlfh", options, &longindex)) != -1) {
		switch (c) {
		case 'r':
			r_opt = 1;
			break;
		case 'l':
			l_opt = 1;
			break;
		case 'f':
			force_opt = 1;
			break;
		case 'h':
			usage(program);
			goto exit;
		default:
			usage(program);
			goto error_exit;
		}
	}

	if (force_opt && l_opt) {
		fprintf(stderr, "Error cannot use -f with -l\n");
		goto error_exit;
	}
	if (force_opt && r_opt) {
		fprintf(stderr, "Error cannot use -f with -r\n");
		goto error_exit;
	}

	get_cux3610_fw_dir();

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "%s: Error opening platform handle. %s.\n", program, strerror(errno));
		goto error_exit;
	}
	cont = 1;
	while (cont) {
		rc = get_next_cux3610(xph, &phy, &bus, &addr, &mod);
		if (rc < 0) {
			fprintf(stderr, "%s: Error finding cux3610 in platform database.\n", program);
			goto error_exit;
		}
		if (!rc) {
			cont = 0;
			continue;
		}
		AMDA = get_amda(xph, mod);
		if (!AMDA) {
			fprintf(stderr, "%s: Error finding cux3610 associated AMDA in platform database.\n", program);
			goto error_exit;
		}
		if (l_opt || !r_opt) {
			rc = get_firmware_file_cux3610_version(file_cux3610_version, AMDA, &generic);
			if (rc < 0) {
				fprintf(stderr, "%s: Error getting file cux3610 version.\n", program);
				goto error_exit;
			}
		}
		if (l_opt) {
			if (generic)
				printf("CUX3610 file version %s\n", file_cux3610_version);
			else
				printf("CUX3610 %s file version %s\n", AMDA, file_cux3610_version);
		}
		if (!force_opt) {
			rc = get_running_cux3610_version(bus, addr, running_cux3610_version);
			if (rc < 0) {
				fprintf(stderr, "%s: Error getting running cux3610 b %d d %d version.\n", program, bus, addr);
				goto error_exit;
			}
		}
		if (!l_opt && !r_opt) {
			if (strcmp(file_cux3610_version, running_cux3610_version) || force_opt) {
				updates++;
				rc = update_cux3610(bus, addr, file_cux3610_version, AMDA, generic);
				if (rc < 0) {
					fprintf(stderr, "%s: Error updating cux3610 b %d d %d.\n", program, bus, addr);
					goto error_exit;
				}
			}
		}
		if (r_opt)
			printf("bus %d addr %d CUX3610 running version %s\n", bus, addr, running_cux3610_version);
	}
	if (!l_opt && !r_opt)
		printf("%d cux3610 updated.\n", updates);
	goto exit;

error_exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	if (updates)
		exit(2);
	exit(EXIT_SUCCESS);
}
