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
#include "xgs_eeprom.h"

#define XGS_FW_DIR "/opt/sophos/npu-fw"
static char *cpld_fw_dir;
static int dt_cpld_present;
static int dt_cpld_bus;
static int dt_cpld_addr;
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
	       "  -r           Print running versions.\n"
	       "  -l           Print file versions.\n"
	       "  -h           Display this help information.\n"
	       "\n"
	       "Returns 0 for no update or a successful update that does not need a power cycle\n"
	       "        1 for error\n"
	       "        2 for successful update and A/C power cycle needed.\n"
	       , program);
}

static int get_running_dt_cpld_version(uint32_t *version)
{
	int rc = 0;
	uint8_t data;
	struct xgs_eeprom_handle *xeh = NULL;

	*version = 0;
	xeh = xgs_eeprom_open(dt_cpld_bus, 8, dt_cpld_addr);
	if (!xeh) {
		dt_cpld_bus -= 2;
		xeh = xgs_eeprom_open(dt_cpld_bus, 8, dt_cpld_addr);
		if (!xeh) {
			rc = -1;
			goto exit;
		}
	}
	rc = xgs_eeprom_smbus_read(xeh, 0xf1, &data);
	if (rc < 0) {
		rc = 0;
		goto exit;
	}
	*version = data;
	rc = 0;
exit:
	if (xeh)
		xgs_eeprom_close(xeh);

	return rc;
}

static int get_running_cpld_version(int cpld_name, uint32_t *cpld_version)
{
	int rc = 0;
	char cpldnameoption[20];
	char cmd[128];
	char version[256];
	char *rcs;
	FILE *f = NULL;

	if (dt_cpld_present) {
		rc = get_running_dt_cpld_version(cpld_version);
		goto exit;
	}
	memset(cpldnameoption, 0, sizeof(cpldnameoption));
	if (cpld_name) {
		if (grand_ridge) {
			snprintf(cmd, sizeof(cmd), "%spidof iesserver >/dev/null 2>&1%s", usessh, usessh2);
			rc = system(cmd);
			if (rc < 0)
				goto exit;
			if (rc) {
				fprintf(stderr, "iesserver is not running. Cannot get module CPLD versions.\n");
				rc = -1;
				goto exit;
			}
		} else {
			snprintf(cmd, sizeof(cmd), "%spidof NetAgent >/dev/null 2>&1%s", usessh, usessh2);
			rc = system(cmd);
			if (rc < 0)
				goto exit;
			if (rc) {
				fprintf(stderr, "NetAgent is not running on the NPU. Cannot get module CPLD versions.\n");
				rc = -1;
				goto exit;
			}
		}
	}
	if (cpld_name)
		snprintf(cpldnameoption, sizeof(cpldnameoption), "-m%c", cpld_name);
	snprintf(cmd, sizeof(cmd), "%sxgs-cpld %s 1%s", usessh, cpldnameoption, usessh2);
	f = popen(cmd, "r");
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	*cpld_version = strtoll(version, NULL, 16) & 0xffffffff;
	if (*cpld_version == 0xffff || *cpld_version == 0xffffffff) {
		fprintf(stderr, "Error reading CPLD version %s\n", cpldnameoption);
		*cpld_version = 0;
	}
exit:
	if (f)
		pclose(f);
	return rc;
}

static int get_firmware_file_cpld_version(const char *amda, const char *revision, uint32_t *cpld_version, int *frev)
{
	int rc = 0;
	int i;
	char cpldnamepref[128];
	char cmd[256];
	char version[256];
	char frevision[3];
	char *rcs;
	FILE *f = NULL;
	int found = 0;

	strcpy(cpldnamepref, amda);
	strcat(cpldnamepref, "r*.vme");
	for (i = 0; cpldnamepref[i]; i++)
		cpldnamepref[i] = tolower(cpldnamepref[i]);
	/* we reverse sort the files to get the right file for the board revision. */
	snprintf(cmd, sizeof(cmd), "cd %s; ls -1r %s", cpld_fw_dir, cpldnamepref);
	f = popen(cmd, "r");
	if (!f) {
		fprintf(stderr, "Error looking for CPLD images in %s.\n", cpld_fw_dir);
		rc = -1;
		goto exit;
	}
	rcs = fgets(version, sizeof(version), f);
	if (!rcs) {
		fprintf(stderr, "Error looking for CPLD images in %s.\n", cpld_fw_dir);
		rc = -1;
		goto exit;
	}
	while (rcs) {
		frevision[0] = version[14];
		frevision[1] = version[15];
		frevision[2] = 0;
		if (strcmp(frevision, revision) <= 0) {
			found = 1;
			rcs = NULL;
			continue;
		}
		rcs = fgets(version, sizeof(version), f);
	}
	pclose(f);
	f = NULL;
	if (!found) {
		fprintf(stderr, "Error finding compatible CPLD image %s %s.\n", amda, revision);
		rc = -1;
		goto exit;
	}
	version[27] = 0;
	*cpld_version = strtoll(version + 17, NULL, 16) & 0xffffffff;
	*frev = strtoll(frevision, NULL, 10);
exit:
	if (f)
		pclose(f);
	return rc;
}

static int parse_cpu_cpld(const char *entry)
{
	int rc = 0;
	int count;

	count = sscanf(entry, "i2c1:%i:%i", &dt_cpld_bus, &dt_cpld_addr);
	if (count != 2)
		rc = -1;

	return rc;
}

static const char *get_cpld_presence(struct xgs_plt_handle *xph, int cpld_name, const char **revision)
{
	int rc;
	char key[128];
	const char *location;
	const char *amda = NULL;
	const char *baseamda = NULL;

	dt_cpld_present = 0;
	if (cpld_name)
		snprintf(key, sizeof(key), "npu0.cpld%c.location", cpld_name);
	else
		snprintf(key, sizeof(key), "npu0.cpld.location");
	location = xgs_plt_get(xph, key);
	if (!location) {
		if (cpld_name)
			goto exit;
		snprintf(key, sizeof(key), "cpu0.cpld.location");
		location = xgs_plt_get(xph, key);
		if (!location)
			goto exit;
		dt_cpld_present = 1;
		rc = parse_cpu_cpld(location);
		if (rc < 0)
			goto exit;
	}
	if (cpld_name)
		snprintf(key, sizeof(key), "npu0.slot%c.assembly.revision", cpld_name);
	else
		snprintf(key, sizeof(key), "npu0.assembly.revision");
	*revision = xgs_plt_get(xph, key);
	if (cpld_name)
		snprintf(key, sizeof(key), "npu0.slot%c.assembly.partno", cpld_name);
	else
		snprintf(key, sizeof(key), "npu0.assembly.partno");
	amda = xgs_plt_get(xph, key);
	snprintf(key, sizeof(key), "npu0.assembly.partno");
	baseamda = xgs_plt_get(xph, key);
	usessh = xgsssh;
	usessh2 = xgsssh2;
	if (!strncmp(baseamda, "AMDA0004", 8)) {
		grand_ridge = 1;
		usessh = "";
		usessh2 = "";
	}
exit:
	return amda;
}

static int update_cpld(int cpld_name, const char *amda, int file_revision, uint32_t cpld_version)
{
	int rc = 0;
	int i;
	char cpldfilename[256];
	char cmd[350];

	snprintf(cpldfilename, sizeof(cpldfilename), "%sr%2.2d_0x%8.8x.vme", amda, file_revision, cpld_version);
	for (i = 0; cpldfilename[i]; i++)
		cpldfilename[i] = tolower(cpldfilename[i]);
	if (cpld_name)
		printf("\nUpdating slot%c to cpld %s\n", cpld_name, cpldfilename);
	else
		printf("\nUpdating to cpld %s\n", cpldfilename);
	if (grand_ridge)
		snprintf(cmd, sizeof(cmd), "cd %s; cp %s /tmp", cpld_fw_dir, cpldfilename);
	else
		snprintf(cmd, sizeof(cmd), "cd %s; xgs-scp-to.sh %s", cpld_fw_dir, cpldfilename);
	rc = system(cmd);
	if (rc < 0)
		goto exit;
	if (cpld_name)
		snprintf(cmd, sizeof(cmd), "%sispvme -m%c /tmp/%s%s", usessh, cpld_name, cpldfilename, usessh2);
	else
		snprintf(cmd, sizeof(cmd), "%sispvme /tmp/%s%s", usessh, cpldfilename, usessh2);
	rc = system(cmd);
	if (rc > 0) {
		fprintf(stderr, "Error with CPLD update\n");
		rc = -1;
		goto exit;
	}
	if (rc < 0) {
		fprintf(stderr, "Error with attempting CPLD update command\n");
		goto exit;
	}
exit:
	return rc;
}

static void get_cpld_fw_dir(void)
{
	char *dir;
	int length;

	if (cpld_fw_dir) {
		free(cpld_fw_dir);
		cpld_fw_dir = NULL;
	}
	dir = getenv("SOPHOS_FW_DIR");
	if (!dir)
		dir = XGS_FW_DIR;
	length = strlen(dir) + strlen("/cpld") + 1;
	cpld_fw_dir = malloc(length);
	snprintf(cpld_fw_dir, length, "%s%s", dir, "/cpld");
}

int main(int argc, char *argv[])
{
	int rc = 0;
	struct xgs_plt_handle *xph = NULL;
	uint32_t running_cpld_version = 0;
	uint32_t file_cpld_version;
	int file_revision;
	const char *amda;
	const char *revision;
	int cpld_names[5] = { 0, 'A', 'B', 'C', 'D' };
	int i;
	int force_opt = 0;
	int l_opt = 0;
	int r_opt = 0;
	int updates = 0;
	int pc_updates = 0;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "force",        0, NULL, 'f' },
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

	get_cpld_fw_dir();

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "%s: Error opening platform handle. %s.\n", program, strerror(errno));
		goto error_exit;
	}
	for (i = 0; i < 5; i++) {
		amda = get_cpld_presence(xph, cpld_names[i], &revision);
		if (amda) {
			if (!force_opt) {
				rc = get_running_cpld_version(cpld_names[i], &running_cpld_version);
				if (rc < 0) {
					fprintf(stderr, "%s: Error getting running cpld version. %s\n", program, amda);
					goto error_exit;
				}
			}
			if (l_opt || !r_opt) {
				rc = get_firmware_file_cpld_version(amda, revision, &file_cpld_version, &file_revision);
				if (rc < 0) {
					fprintf(stderr, "%s: Error getting file cpld version. %s\n", program, amda);
					goto error_exit;
				}
			}
			if (!l_opt && !r_opt) {
				if (file_cpld_version > running_cpld_version || force_opt) {
					if (dt_cpld_present || cpld_names[i] == 'A' || cpld_names[i] == 'B') {
						updates++;

					} else {
						updates++;
						pc_updates++;
					}
					rc = update_cpld(cpld_names[i], amda, file_revision, file_cpld_version);
					if (rc < 0) {
						fprintf(stderr, "%s: Error updating CPLD. %s\n", program, amda);
						goto error_exit;
					}
				}
			}
			if (l_opt) {
				if (cpld_names[i])
					printf("slot%c file CPLD for %s is version 0x%8.8x\n", cpld_names[i], amda, file_cpld_version);
				else
					printf("base file CPLD for %s is version 0x%8.8x\n", amda, file_cpld_version);
			}
			if (r_opt) {
				if (cpld_names[i])
					printf("slot%c running CPLD for %s is version 0x%8.8x\n", cpld_names[i], amda, running_cpld_version);
				else
					printf("base running CPLD for %s is version 0x%8.8x\n", amda, running_cpld_version);
			}
		}
	}
	if (!r_opt && !l_opt)
		printf("%d CPLDs updated.\n", updates);
	if (pc_updates)
		printf("Power cycle required not just a reboot.\n");
	goto exit;

error_exit:
	if (xph)
		xgs_plt_close(xph);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	if (pc_updates)
		exit(2);
	exit(EXIT_SUCCESS);
}
