/*
 * Copyright 2025 Sophos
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

static void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Options:\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int get_dmi_serial_number(void)
{
	int rc = 0;
	char buf[256];
	char buf2[256];
	char *rcs;
	FILE *f = NULL;

	f = popen("dmidecode -t1 | grep \"Version\" | cut -d\":\" -f2 | cut -d\" \" -f2", "r");
	if (!f) {
		fprintf(stderr, "Error getting SMBIOS Version.\n");
		rc = -1;
		goto exit;
	}
	rcs = fgets(buf, sizeof(buf), f);
	if (!rcs) {
		fprintf(stderr, "Error getting SMBIOS Version.\n");
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = popen("dmidecode -t1 | grep \"Product Name\" | cut -d\":\" -f2 | cut -d\" \" -f2", "r");
	if (!f) {
		fprintf(stderr, "Error getting SMBIOS Product Name.\n");
		rc = -1;
		goto exit;
	}
	rcs = fgets(buf2, sizeof(buf2), f);
	if (!rcs) {
		fprintf(stderr, "Error getting SMBIOS Product Name.\n");
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	buf2[3] = 0;
	printf("SMBIOS Product Name: %s Number: %s\n", buf2, buf);
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "6580", 4)) {
		rc = 6580;
		goto exit;
	}
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "7580", 4)) {
		rc = 7580;
		goto exit;
	}
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "7500", 4)) {
		rc = 7500;
		goto exit;
	}
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "8500", 4)) {
		rc = 8500;
		goto exit;
	}
	if (!strncmp(buf2, "NDR", 3) && !strncmp(buf, "7500", 4)) {
		rc = 2000; /* old number still used to not overlap with XGS7500 */
		goto exit;
	}
exit:
	if (f)
		pclose(f);
	return rc;
}

static const char *copy_vpd_data(struct xgs_plt_handle *xph, struct xgs_plt_handle *vpd, const char *key)
{
	int rc;
	const char *value = NULL;
	char key2[128];

	snprintf(key2, sizeof(key2), "npu0.%s", key);
	value = xgs_plt_get(xph, key2);
	if (!value) {
		fprintf(stderr, "Error reading vpd platform data for key %s. %s.\n",  key2, strerror(errno));
		value = NULL;
		goto exit;
	}
	rc = xgs_plt_set(vpd, key, value);
	if (rc < 0) {
		fprintf(stderr, "Error setting vpd %s=%s\n", key, value);
		value = NULL;
		goto exit;
	}
exit:
	return value;
}

static int make_vpd_bin(int sn)
{
	int rc;
	char class[2];
	const char *value = NULL;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_plt_handle *vpd = NULL;

	memset(class, 0, sizeof(class));
	if (sn != 7500 && sn != 8500 && sn != 6580 && sn != 7580 && sn != 2000) {
		fprintf(stderr, "Error must be ran on a 2Ub or 2U80 machine with SMBIOS programmed.\n");
		rc = -1;
		goto exit;
	}
	if (sn == 7500)
		class[0] = 'a';
	if (sn == 8500)
		class[0] = 'b';
	if (sn == 6580)
		class[0] = 'a';
	if (sn == 7580)
		class[0] = 'b';
	if (sn == 2000)
		class[0] = 'b';
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform handle. Has xgs-host-startup.sh been ran? %s.\n",  strerror(errno));
		rc = -1;
		goto exit;
	}
	vpd = xgs_plt_open_name("/tmp/vpd.bin", O_RDWR);
	if (!vpd) {
		fprintf(stderr, "Error opening vpd platform handle. %s.\n",  strerror(errno));
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "assembly.partno");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "assembly.revision");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "assembly.serial");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "assembly.vendor");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "eth.mac");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "eth.macs");
	if (!value) {
		rc = -1;
		goto exit;
	}
	value = copy_vpd_data(xph, vpd, "class");
	if (sn == 6580 || sn == 7580 || sn == 2000) {
		if (!value)
			value = "";
	} else {
		if (!value) {
			rc = -1;
			goto exit;
		}
	}
	printf("Changing class from %s to %s\n", value, class);
	rc = xgs_plt_set(vpd, "class", class);
	if (rc < 0) {
		fprintf(stderr, "Error setting vpd class=%s\n", class);
		rc = -1;
		goto exit;
	}
	rc = 0;
exit:
	if (xph)
		xgs_plt_close(xph);
	if (vpd)
		xgs_plt_close(vpd);
	return rc;
}

static int update_vpd(void)
{
	int rc = 0;

	rc = system("xgs-scp-to.sh /tmp/vpd.bin");
	if (rc < 0) {
		fprintf(stderr, "Error copying vpd file to NPU. %s.\n", strerror(errno));
		goto exit;
	}
	rc = system("xgs-ssh.sh xgs-cpld 8 0x82fd0160");
	if (rc < 0) {
		fprintf(stderr, "Error removing vpd EEPROM write protect. %s.\n", strerror(errno));
		goto exit;
	}
	rc = system("xgs-ssh.sh xgs-eeprom -b 0 -d 0x57 -p 1 -w /tmp/vpd.bin");
	if (rc < 0) {
		fprintf(stderr, "Error writing vpd file to EEPROM. %s.\n", strerror(errno));
		goto exit;
	}
	rc = system("xgs-ssh.sh xgs-eeprom -t0:0x57");
	if (rc < 0) {
		fprintf(stderr, "Error with vpd EEPROM test. %s.\n", strerror(errno));
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	int sn;
	int c, longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
	};

	while ((c = getopt_long(argc, argv, "h", options, &longindex)) != -1) {
		switch (c) {
		case 'h':
			usage(program);
			goto exit;
		default:
			usage(program);
			goto error_exit;
		}
	}

	rc = get_dmi_serial_number();
	if (rc < 0)
		goto error_exit;
	sn = rc;
	rc = make_vpd_bin(sn);
	if (rc < 0)
		goto error_exit;
	rc = update_vpd();
	if (rc < 0)
		goto error_exit;

	goto exit;

error_exit:
	exit(EXIT_FAILURE);
exit:
	exit(EXIT_SUCCESS);
}
