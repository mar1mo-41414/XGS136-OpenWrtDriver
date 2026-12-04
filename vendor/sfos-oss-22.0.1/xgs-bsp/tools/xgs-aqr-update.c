/*
 * Copyright 2020 Sophos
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
char *aqr412_fw_dir;
char *aqr415_fw_dir;
#define AQR_VERSION_LENGTH (26)

static void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Options:\n"
	       "  -f           Force updates.\n"
	       "  -r           Print running version.\n"
	       "  -l           Print file version.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int get_running_aqr_version(int bus, int addr, char *aqr_version)
{
	int rc = 0;
	char cmd[128];
	char version[256];
	char *rcs;
	FILE *f = NULL;

	snprintf(cmd, sizeof(cmd), "xgs-ssh.sh \"aqrflash -b %d -d %d -v\"", bus, addr);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	version[36] = 0;
	strcpy(aqr_version, version + 16);
exit:
	if (f)
		pclose(f);
	return rc;
}

static int get_firmware_file_aqr_version(char *aqr_version, const char *AMDA, int aqr_phy_type, int *generic)
{
	int rc = 0;
	char cmd[256];
	char version[256];
	char *rcs;
	FILE *f = NULL;
	const char *aqr_fw_dir;

	aqr_fw_dir = aqr412_fw_dir;
	if (aqr_phy_type == 415)
		aqr_fw_dir = aqr415_fw_dir;

	*generic = 0;
	snprintf(cmd, sizeof(cmd), "cd %s; ls aqr%3.3dc_%s_0x*.cld 2>&1", aqr_fw_dir, aqr_phy_type, AMDA);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	pclose(f);
	f = NULL;
	if (rcs) {
		if (version[0] == 'a' && version[1] == 'q' && version[2] == 'r') {
			version[42] = 0;
			strcpy(aqr_version, version + 22);
			goto exit;
		}
	}
	*generic = 1;
	snprintf(cmd, sizeof(cmd), "cd %s; ls aqr%3.3dc_0x*.cld", aqr_fw_dir, aqr_phy_type);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	version[28] = 0;
	strcpy(aqr_version, version + 8);
exit:
	if (f)
		pclose(f);
	return rc;
}

static int get_next_aqr_db(struct xgs_plt_handle *xph, int *phy, int *bus, int *addr, int *mod, int *aqr_phy_type)
{
	int rc = 0;
	int count;
	char key[128];
	const char *aqr;
	const char *mods;
	int phy_count;

	*mod = 0;
	phy_count = xgs_plt_get_phy_count(xph);
	while (*phy < phy_count) {
		*aqr_phy_type = 412;
		snprintf(key, sizeof(key), "npu0.phy%d.AQR412", *phy);
		aqr = xgs_plt_get(xph, key);
		if (!aqr) {
			*aqr_phy_type = 415;
			snprintf(key, sizeof(key), "npu0.phy%d.AQR415", *phy);
			aqr = xgs_plt_get(xph, key);
		}
		if (!aqr) {
			(*phy)++;
			continue;
		}
		count = sscanf(aqr, "mdio45:%i:%i", bus, addr);
		if (count != 2) {
			rc = -1;
			errno = EINVAL;
			goto exit;
		}
		if (*addr & 3) {
			(*phy)++;
			continue;
		}
		snprintf(key, sizeof(key), "npu0.phy%d.mod", *phy);
		mods = xgs_plt_get(xph, key);
		if (mods)
			*mod = mods[0];
		(*phy)++;
		rc = 1;
		goto exit;
	}
	if (*phy == 999)
		goto exit;
	*aqr_phy_type = 412;
	snprintf(key, sizeof(key), "npu0.firmware.AQR412");
	aqr = xgs_plt_get(xph, key);
	if (!aqr) {
		*aqr_phy_type = 415;
		snprintf(key, sizeof(key), "npu0.firmware.AQR415");
		aqr = xgs_plt_get(xph, key);
	}
	if (!aqr)
		goto exit;
	count = sscanf(aqr, "mdio45:%i:%i", bus, addr);
	if (count != 2) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*phy = 999;
	rc = 1;
exit:
	return rc;
}

static int get_next_aqr(struct xgs_plt_handle *xph, int *phy, int *bus, int *addr, int *mod, int *aqr_phy_type)
{
	int rc = 0;
	int count;
	char cmd[128];
	char model[128];
	char *rcs;
	FILE *f = NULL;

	rc = get_next_aqr_db(xph, phy, bus, addr, mod, aqr_phy_type);
	if (rc < 0)
		goto exit;
	if (*aqr_phy_type != 412)
		goto exit;

	snprintf(cmd, sizeof(cmd), "xgs-ssh.sh \"aqrflash -b %d -d %d -m\"", *bus, *addr);
	f = popen(cmd, "r");
	rcs = fgets(model, sizeof(model), f);
	if (!rcs) {
		*aqr_phy_type = 412;
		goto exit;
	}
	pclose(f);
	f = NULL;
	model[13] = 0;
	count = sscanf(model, "PHY model %i", aqr_phy_type);
	if (count != 1) {
		*aqr_phy_type = 412;
		goto exit;
	}
exit:
	if (f)
		pclose(f);

	return rc;
}

static int update_aqr(int bus, int addr, char *aqr_version, const char *AMDA, int aqr_phy_type, int generic)
{
	int rc = 0;
	char aqrfilename[256];
	char cmd[350];
	const char *aqr_fw_dir;

	aqr_fw_dir = aqr412_fw_dir;
	if (aqr_phy_type == 415)
		aqr_fw_dir = aqr415_fw_dir;

	if (generic)
		snprintf(aqrfilename, sizeof(aqrfilename), "aqr%3.3dc_%s.cld", aqr_phy_type, aqr_version);
	else
		snprintf(aqrfilename, sizeof(aqrfilename), "aqr%3.3dc_%s_%s.cld", aqr_phy_type, AMDA, aqr_version);
	printf("\nUpdating aqr%3.3dc at b %d d %d to %s\n", aqr_phy_type, bus, addr, aqrfilename);
	snprintf(cmd, sizeof(cmd), "cd %s; xgs-scp-to.sh %s", aqr_fw_dir, aqrfilename);
	rc = system(cmd);
	if (rc < 0)
		goto exit;
	snprintf(cmd, sizeof(cmd), "xgs-ssh.sh \"aqrflash -b %d -d %d -f /tmp/%s\"", bus, addr, aqrfilename);
	rc = system(cmd);
	if (rc < 0)
		goto exit;
exit:
	return rc;
}

static void get_aqr_fw_dir(void)
{
	char *dir;
	int length;

	if (aqr412_fw_dir) {
		free(aqr412_fw_dir);
		aqr412_fw_dir = NULL;
	}
	if (aqr415_fw_dir) {
		free(aqr415_fw_dir);
		aqr415_fw_dir = NULL;
	}
	dir = getenv("SOPHOS_FW_DIR");
	if (!dir)
		dir = XGS_FW_DIR;
	length = strlen(dir) + strlen("/aqr412c") + 1;
	aqr412_fw_dir = malloc(length);
	aqr415_fw_dir = malloc(length);
	snprintf(aqr412_fw_dir, length, "%s%s", dir, "/aqr412c");
	snprintf(aqr415_fw_dir, length, "%s%s", dir, "/aqr415c");
}

static const char *get_amda(struct xgs_plt_handle *xph, int mod)
{
	char key[128];
	const char *me;

	me = xgs_plt_get_me(xph);
	if (mod)
		snprintf(key, sizeof(key), "%s.slot%c.assembly.partno", me, mod);
	else
		snprintf(key, sizeof(key), "%s.assembly.partno", me);
	return xgs_plt_get(xph, key);
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	char running_aqr_version[AQR_VERSION_LENGTH];
	char file_aqr_version[AQR_VERSION_LENGTH];
	int phy = 0;
	int bus;
	int addr;
	int cont;
	int mod;
	int generic = 0;
	int force_opt = 0;
	int l_opt = 0;
	int r_opt = 0;
	int updates412 = 0;
	int updates415 = 0;
	int c;
	int longindex;
	int aqr_phy_type = 0;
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

	get_aqr_fw_dir();

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "%s: Error opening platform handle. %s.\n", program, strerror(errno));
		goto error_exit;
	}
	cont = 1;
	while (cont) {
		rc = get_next_aqr(xph, &phy, &bus, &addr, &mod, &aqr_phy_type);
		if (rc < 0) {
			fprintf(stderr, "%s: Error finding aqr phy in platform database.\n", program);
			goto error_exit;
		}
		if (!rc) {
			cont = 0;
			continue;
		}
		AMDA = get_amda(xph, mod);
		if (!AMDA) {
			fprintf(stderr, "%s: Error finding aqr%3.3d associated AMDA in platform database.\n", program, aqr_phy_type);
			goto error_exit;
		}
		if (l_opt || !r_opt) {
			rc = get_firmware_file_aqr_version(file_aqr_version, AMDA, aqr_phy_type, &generic);
			if (rc < 0) {
				fprintf(stderr, "%s: Error getting file aqr%3.3d version.\n", program, aqr_phy_type);
				goto error_exit;
			}
		}
		if (l_opt) {
			if (generic)
				printf("AQR%3.3d file version %s\n", aqr_phy_type, file_aqr_version);
			else
				printf("AQR%3.3d %s file version %s\n", aqr_phy_type, AMDA, file_aqr_version);
		}
		if (!force_opt) {
			rc = get_running_aqr_version(bus, addr, running_aqr_version);
			if (rc < 0) {
				fprintf(stderr, "%s: Error getting running aqr%3.3d b %d d %d version.\n", program, aqr_phy_type, bus, addr);
				goto error_exit;
			}
		}
		if (!l_opt && !r_opt) {
			if (strcmp(file_aqr_version, running_aqr_version) || force_opt) {
				if (aqr_phy_type == 415)
					updates415++;
				else
					updates412++;
				rc = update_aqr(bus, addr, file_aqr_version, AMDA, aqr_phy_type, generic);
				if (rc < 0) {
					fprintf(stderr, "%s: Error updating aqr%3.3d b %d d %d.\n", program, aqr_phy_type, bus, addr);
					goto error_exit;
				}
			}
		}
		if (r_opt)
			printf("bus %d addr %d AQR running version %s\n", bus, addr, running_aqr_version);
	}
	if (!l_opt && !r_opt) {
		printf("%d aqr412c updated.\n", updates412);
		printf("%d aqr415c updated.\n", updates415);
	}
	goto exit;

error_exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_SUCCESS);
}
