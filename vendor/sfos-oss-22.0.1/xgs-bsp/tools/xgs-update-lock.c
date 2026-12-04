/*
 * Copyright 2023 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <getopt.h>
#include <sys/file.h>

static void usage(const char *program)
{
	printf("Usage: %s [options] file_descriptor\n"
	       "manipulate file locks from a file descriptor like the\n"
	       "standard utility flock. The default is to use a blocking lock.\n"
	       "\n"
	       "Options:\n"
	       "  -n --noblock  Use a non blocking lock\n"
	       "  -u --unlock   Unlock rather than lock\n"
	       "  -h            Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	int type = LOCK_EX;
	int block = 0;
	int fd = 0;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "nonblock",     0, NULL, 'n' },
		{ "unlock",       0, NULL, 'u' },
	};

	while ((c = getopt_long(argc, argv, "nuh", options, &longindex)) != -1) {
		switch (c) {
		case 'n':
			block = LOCK_NB;
			break;
		case 'u':
			type = LOCK_UN;
			break;
		case 'h':
			usage(argv[0]);
			goto exit;
		default:
			usage(argv[0]);
			rc = -1;
			goto exit;
		}
	}
	argc -= optind - 1;
	argv += optind - 1;
	if (argc != 2) {
		fprintf(stderr, "%s: You must specify a file descriptor number.\n", program);
		rc = -1;
		goto exit;
	}

	sscanf(argv[1], "%i", &fd);
	if (fd < 0) {
		fprintf(stderr, "%s: file descriptor must be greater than 0\n", program);
		rc = -1;
		goto exit;
	}
	while (flock(fd, type | block)) {
		switch (errno) {
		case EWOULDBLOCK:
			exit(3);
		case EINTR:
			continue;
		default:
			rc = -1;
			goto exit;
		}
	}

exit:
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
