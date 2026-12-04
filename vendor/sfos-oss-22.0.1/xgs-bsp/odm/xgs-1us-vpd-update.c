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
#include "xgs_cpld.h"

#define BIT(bit) (1 << (bit))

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
		fprintf(stderr, "Error getting SMBIOS product number.\n");
		rc = -1;
		goto exit;
	}
	rcs = fgets(buf, sizeof(buf), f);
	if (!rcs) {
		fprintf(stderr, "Error getting SMBIOS product number.\n");
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = popen("dmidecode -t1 | grep \"Product Name\" | cut -d\":\" -f2 | cut -d\" \" -f2", "r");
	if (!f) {
		fprintf(stderr, "Error getting SMBIOS product name.\n");
		rc = -1;
		goto exit;
	}
	rcs = fgets(buf2, sizeof(buf2), f);
	if (!rcs) {
		fprintf(stderr, "Error getting SMBIOS product name.\n");
		rc = -1;
		goto exit;
	}
	pclose(f);
	f = NULL;
	buf2[3] = 0;
	printf("SMBIOS Product Name: %s Number: %s\n", buf2, buf);
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "2380", 4)) {
		rc = 2380;
		goto exit;
	}
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "3180", 4)) {
		rc = 3180;
		goto exit;
	}
	if (!strncmp(buf2, "XGS", 3) && !strncmp(buf, "3380", 4)) {
		rc = 3380;
		goto exit;
	}
	if (!strncmp(buf2, "NDR", 3) && !strncmp(buf, "3300", 4)) {
		rc = 1000;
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
	const char *partno = NULL;

	memset(class, 0, sizeof(class));
	if (sn != 2380 && sn != 3180 && sn != 3380 && sn != 1000) {
		fprintf(stderr, "Error must be ran on a 1us-80 machine with SMBIOS programmed.\n");
		rc = -1;
		goto exit;
	}
	if (sn == 2380 || sn == 3380)
		class[0] = 'a';
	if (sn == 3180 || sn == 1000)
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
	partno = xgs_plt_get(xph, "npu0.assembly.partno");
	if (!partno) {
		fprintf(stderr, "Error reading vpd platform data for key npu0.assembly.partno. %s.\n",  strerror(errno));
		rc = -1;
		goto exit;
	}
	if (strcmp(partno, "AMDA0004-0002") && strcmp(partno, "AMDA0004-0003")) {
		fprintf(stderr, "Error Only AMDA0004-0002 and AMDA0004-0003 allow class to be set. %s does not allow class.\n", partno);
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
	if (!value)
		value = "";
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

static int remove_vpd_wp(void)
{
	int rc = 0;
	struct xgs_cpld_handle *xch = NULL;
	uint32_t data;

	xch = xgs_cpld_open();
	if (!xch) {
		fprintf(stderr, "Error opening cpld. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	rc = xgs_cpld_read(xch, 0, 8, &data);
	if (rc < 0) {
		fprintf(stderr, "Error reading cpld register 8. %s.\n", strerror(errno));
		goto exit;
	}
	data &= ~BIT(31);
	rc = xgs_cpld_write(xch, 0, 8, data);
	if (rc < 0) {
		fprintf(stderr, "Error writing cpld register 8. %s.\n", strerror(errno));
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int update_vpd(void)
{
	int rc = 0;

	rc = remove_vpd_wp();
	if (rc < 0) {
		fprintf(stderr, "Error removing vpd EEPROM write protect. %s.\n", strerror(errno));
		goto exit;
	}
	rc = system("xgs-eeprom -b 0 -d 0x57 -p 1 -w /tmp/vpd.bin");
	if (rc < 0) {
		fprintf(stderr, "Error writing vpd file to EEPROM. %s.\n", strerror(errno));
		goto exit;
	}
	sleep(1);
	rc = system("xgs-eeprom -t0:0x57");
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
