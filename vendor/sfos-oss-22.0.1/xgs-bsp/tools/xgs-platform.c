/*
 * Copyright Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <getopt.h>

#include "xgs_platform.h"

#define UNUSED(x) (void)(x)

void usage(const char *program)
{
	printf("Usage: %s [key]\n"
	       "\n"
#ifndef __x86_64__
	       "  -s           Display silicon rev for 1UL/2Ua.\n"
#endif
	       "  -b           Display bare value without key for lookups.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int dump_plt_db(struct xgs_plt_handle *xph)
{
	const char *key;
	const char *val;
	void *ptr = NULL;

	key = xgs_plt_key_next(xph, &ptr);
	while (key) {
		val = xgs_plt_get(xph, key);
		printf("%s=%s\n", key, val);
		key = xgs_plt_key_next(xph, &ptr);
	}
	return 0;
}

static int dump_plt_key(struct xgs_plt_handle *xph, const char *key, int bare)
{
	const char *val;

	val = xgs_plt_get(xph, key);
	if (val) {
		if (bare)
			printf("%s\n", val);
		else
			printf("%s=%s\n", key, val);
	} else {
		printf("key %s not found.\n", key);
	}

	return 0;
}

int check_soc_rev(struct xgs_plt_handle *xph)
{
#ifndef __x86_64__
	unsigned long reg_val;
	const char *system;

	/* Get Platform Model */
	system = xgs_plt_me_get(xph, "assembly.partno");
	if (!system) {
		fprintf(stderr, "error getting assembly type\n");
		return -1;
	}
	if (!strncmp(system, "AMDA0203", 8) || !strncmp(system, "AMDA0204", 8) ||
	    !strncmp(system, "AMDA0225", 8) || !strncmp(system, "AMDA0228", 8)) {
		/* Read the chip type for 1UL/2Ua */
		asm("mrs %0, MIDR_EL1" : "=r" (reg_val));
		if ((reg_val & 0xf0ff0) == 0x30b20)
			printf("CN96XX DX silicon detected\n");
		else
			printf("CN96XX CX silicon detected\n");
	} else {
		printf("Not a 1UL/2Ua platform\n");
	}
#else
	UNUSED(xph);
	printf("Option -s must be used on the NPU\n");
#endif
	return 0;
}

int main(int argc, char *argv[])
{
	struct xgs_plt_handle *xph;
	int s_opt = 0;
	int b_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "help",     0, NULL, 'h' },
		{ "bare",     0, NULL, 'b' },
		{ "silicon",  0, NULL, 's' }
	};
	while ((c = getopt_long(argc, argv, "sbh", options, &longindex)) != -1) {
		switch (c) {
		case 's':
			s_opt = 1;
			break;
		case 'b':
			b_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	if (argc > 2 && !b_opt) {
		fprintf(stderr, "Unexpected argument after options\n");
		exit(EXIT_FAILURE);
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform db. %s\n", strerror(errno));
		exit(1);
	}
	if (s_opt) {
		check_soc_rev(xph);
		goto exit;
	}
	if (argc == 1)
		dump_plt_db(xph);
	else
		dump_plt_key(xph, argv[argc - 1], b_opt);

exit:
	xgs_plt_close(xph);
	return 0;
}
