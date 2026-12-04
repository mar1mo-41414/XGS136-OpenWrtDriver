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

#define SCP_NB1FW_INFO   0x10400
#define INFO_MAGIC       "CVM_CLIB"
#define INFO_VERSION     0

struct rom_clib {
	uint8_t  magic[8];
	uint8_t  pad[7];
	uint8_t  ver;
	uint64_t offset;
	uint64_t size;
	uint32_t rom_script_size;
	uint32_t rom_script_offset;
	uint32_t rom_script_chksum;
	uint32_t pad2[5];
	uint64_t csib_sig[8];
	uint64_t pad3[12];
};

static void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Options:\n"
	       "  -e scriptfile Extract ROM script to file.\n"
	       "  -i scriptfile Insert ROM script from file.\n"
	       "  -f ubootfile  Uboot image file to insert the script in.\n"
	       "  -h            Display this help information.\n"
	       , program);
}

static uint32_t scr_chksum(const void *rom_script, uint32_t len)
{
	uint32_t csum = 0;
	const uint32_t *ptr;

	for (ptr = (uint32_t *)rom_script; ptr < (uint32_t *)(rom_script + len); ptr++) {
		csum += *ptr;
		csum += (csum < *ptr) ? 1 : 0;
	}

	return csum;
}

static int extract_rom_script(const char *outfilename)
{
	int rc = 0;
	int infile = -1;
	int outfile = -1;
	struct rom_clib *rcl = NULL;
	off_t loc;
	ssize_t len;
	uint8_t *rs = NULL;
	uint32_t checksum = 0;

	infile = open("/dev/mtd0", O_RDONLY);
	if (infile < 0) {
		fprintf(stderr, "Error opening /dev/mtd0 read only %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	outfile = open(outfilename, O_WRONLY | O_CREAT, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (outfile < 0) {
		fprintf(stderr, "Error opening %s write only %s\n", outfilename, strerror(errno));
		rc = -1;
		goto exit;
	}
	rcl = calloc(1, sizeof(*rcl));
	if (!rcl) {
		fprintf(stderr, "Error callocing for rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	loc = lseek(infile, SCP_NB1FW_INFO, SEEK_SET);
	if (loc < 0) {
		fprintf(stderr, "Error seeking for rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(infile, rcl, sizeof(*rcl));
	if (len < (ssize_t)sizeof(*rcl)) {
		fprintf(stderr, "Error reading rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (memcmp(rcl->magic, INFO_MAGIC, sizeof(rcl->magic))) {
		fprintf(stderr, "Error with rom_clib magic.");
		rc = -1;
		goto exit;
	}
	if (rcl->ver != INFO_VERSION) {
		fprintf(stderr, "Error with rom_clib version. Found %d should be %d\n", rcl->ver, INFO_VERSION);
		rc = -1;
		goto exit;
	}
	if (rcl->rom_script_size > 0) {
		rs = calloc(1, rcl->rom_script_size);
		if (!rs) {
			fprintf(stderr, "Error callocing for rom script %s\n", strerror(errno));
			rc = -1;
			goto exit;
		}
		loc = lseek(infile, rcl->rom_script_offset, SEEK_SET);
		if (loc < 0) {
			fprintf(stderr, "Error seeking for rom script %s\n", strerror(errno));
			rc = -1;
			goto exit;
		}
		len = read(infile, rs, rcl->rom_script_size);
		if (len < rcl->rom_script_size) {
			fprintf(stderr, "Error reading rom script %s\n", strerror(errno));
			rc = -1;
			goto exit;
		}
		checksum = scr_chksum(rs, rcl->rom_script_size);
		if (checksum != rcl->rom_script_chksum) {
			fprintf(stderr, "Error with rom script checksum calculated 0x%x should be 0x%x\n", checksum, rcl->rom_script_chksum);
			rc = -1;
			goto exit;
		}
	}
	printf("Read rom script offset 0x%x size 0x%x checksum 0x%x\n", rcl->rom_script_offset, rcl->rom_script_size, checksum);
	len = write(outfile, rcl, sizeof(*rcl));
	if (len < (ssize_t)sizeof(*rcl)) {
		fprintf(stderr, "Error writing rom script rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (rcl->rom_script_size > 0) {
		len = write(outfile, rs, rcl->rom_script_size);
		if (len < (ssize_t)rcl->rom_script_size) {
			fprintf(stderr, "Error writing rom script %s\n", strerror(errno));
			rc = -1;
			goto exit;
		}
	}
	rc = 0;
exit:
	if (rcl)
		free(rcl);
	if (rs)
		free(rs);
	if (infile > -1)
		close(infile);
	if (outfile > -1)
		close(outfile);
	return rc;
}

static int insert_rom_script(const char *scriptfilename, const char *ubootfilename)
{
	int rc = 0;
	int scriptfile = -1;
	int ubootfile = -1;
	struct rom_clib *script_rcl = NULL;
	struct rom_clib *uboot_rcl = NULL;
	off_t loc;
	ssize_t len;
	uint8_t *rs = NULL;
	uint32_t checksum;

	scriptfile = open(scriptfilename, O_RDONLY);
	if (scriptfile < 0) {
		fprintf(stderr, "Error opening %s read only %s\n", scriptfilename, strerror(errno));
		rc = -1;
		goto exit;
	}
	ubootfile = open(ubootfilename, O_RDWR);
	if (ubootfile < 0) {
		fprintf(stderr, "Error opening %s read write %s\n", ubootfilename, strerror(errno));
		rc = -1;
		goto exit;
	}
	script_rcl = calloc(1, sizeof(*script_rcl));
	if (!script_rcl) {
		fprintf(stderr, "Error callocing for script rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	uboot_rcl = calloc(1, sizeof(*uboot_rcl));
	if (!uboot_rcl) {
		fprintf(stderr, "Error callocing for uboot rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(scriptfile, script_rcl, sizeof(*script_rcl));
	if (len < (ssize_t)sizeof(*script_rcl)) {
		fprintf(stderr, "Error reading script rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (memcmp(script_rcl->magic, INFO_MAGIC, sizeof(script_rcl->magic))) {
		fprintf(stderr, "Error with script rom_clib magic.");
		rc = -1;
		goto exit;
	}
	if (script_rcl->ver != INFO_VERSION) {
		fprintf(stderr, "Error with script rom_clib version. Found %d should be %d\n", script_rcl->ver, INFO_VERSION);
		rc = -1;
		goto exit;
	}
	loc = lseek(ubootfile, SCP_NB1FW_INFO, SEEK_SET);
	if (loc < 0) {
		fprintf(stderr, "Error seeking for uboot rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(ubootfile, uboot_rcl, sizeof(*uboot_rcl));
	if (len < (ssize_t)sizeof(*uboot_rcl)) {
		fprintf(stderr, "Error reading uboot rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (memcmp(uboot_rcl->magic, INFO_MAGIC, sizeof(uboot_rcl->magic))) {
		fprintf(stderr, "Error with uboot rom_clib magic.");
		rc = -1;
		goto exit;
	}
	if (uboot_rcl->ver != INFO_VERSION) {
		fprintf(stderr, "Error with uboot_rom_clib version. Found %d should be %d\n", uboot_rcl->ver, INFO_VERSION);
		rc = -1;
		goto exit;
	}
	if (script_rcl->rom_script_size == 0) {
		fprintf(stderr, "Error with 0 length rom script\n");
		rc = -1;
		goto exit;
	}
	rs = calloc(1, script_rcl->rom_script_size);
	if (!rs) {
		fprintf(stderr, "Error callocing for rom script %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	len = read(scriptfile, rs, script_rcl->rom_script_size);
	if (len < script_rcl->rom_script_size) {
		fprintf(stderr, "Error reading rom script %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	loc = lseek(ubootfile, script_rcl->rom_script_offset, SEEK_SET);
	if (loc < 0) {
		fprintf(stderr, "Error seeking for rom script location %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	checksum = scr_chksum(rs, script_rcl->rom_script_size);
	if (checksum != script_rcl->rom_script_chksum) {
		fprintf(stderr, "Error with rom script checksum calculated 0x%x should be 0x%x\n", checksum, script_rcl->rom_script_chksum);
		rc = -1;
		goto exit;
	}
	len = write(ubootfile, rs, script_rcl->rom_script_size);
	if (len < (ssize_t)script_rcl->rom_script_size) {
		fprintf(stderr, "Error writing rom script %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	loc = lseek(ubootfile, SCP_NB1FW_INFO, SEEK_SET);
	if (loc < 0) {
		fprintf(stderr, "Error seeking for uboot rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	uboot_rcl->rom_script_offset = script_rcl->rom_script_offset;
	uboot_rcl->rom_script_size = script_rcl->rom_script_size;
	uboot_rcl->rom_script_chksum = script_rcl->rom_script_chksum;
	len = write(ubootfile, uboot_rcl, sizeof(*uboot_rcl));
	if (len < (ssize_t)sizeof(*uboot_rcl)) {
		fprintf(stderr, "Error writing rom_clib %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	printf("Wrote rom script offset 0x%x size 0x%x checksum 0x%x\n", script_rcl->rom_script_offset, script_rcl->rom_script_size, checksum);

	rc = 0;
exit:
	if (script_rcl)
		free(script_rcl);
	if (uboot_rcl)
		free(uboot_rcl);
	if (rs)
		free(rs);
	if (scriptfile > -1)
		close(scriptfile);
	if (ubootfile > -1)
		close(ubootfile);
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	const char *e_opt = NULL;
	const char *i_opt = NULL;
	const char *f_opt = NULL;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "extract",      1, NULL, 'e' },
		{ "insert",       1, NULL, 'i' },
		{ "file",         1, NULL, 'f' },
	};

	while ((c = getopt_long(argc, argv, "e:i:f:h", options, &longindex)) != -1) {
		switch (c) {
		case 'e':
			e_opt = optarg;
			break;
		case 'i':
			i_opt = optarg;
			break;
		case 'f':
			f_opt = optarg;
			break;
		case 'h':
			usage(program);
			goto exit;
		default:
			usage(program);
			goto error_exit;
		}
	}
	if (e_opt && i_opt) {
		fprintf(stderr, "Cannot have both -i and -e\n");
		goto error_exit;
	}
	if (e_opt && f_opt) {
		fprintf(stderr, "Cannot have both -i and -f\n");
		goto error_exit;
	}
	if (i_opt && !f_opt) {
		fprintf(stderr, "You must have -f with -i\n");
		goto error_exit;
	}

	if (e_opt) {
		rc = extract_rom_script(e_opt);
		if (rc < 0)
			goto error_exit;
	}
	if (i_opt) {
		rc = insert_rom_script(i_opt, f_opt);
		if (rc < 0)
			goto error_exit;
	}

	goto exit;

error_exit:
	exit(EXIT_FAILURE);
exit:
	exit(EXIT_SUCCESS);
}
