/*
 * Copyright 2022- Sophos Limited.  All rights reserved.
 *
 * @file  xgs_log_fwd.c
 * @brief A small utility for forwarding udp/tcp message from busybox syslog to
 *        a remote syslog daemon
 *
 */

#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

#include <arpa/inet.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>

/*
 * Definitions
 */

#define BIT(bit) (1 << (bit))

/* Read up to N bytes of the address file */
#define ADDRESS_FILE_MAX 1024

/* Maximum UDP frame size */
#define UDP_MAX_SZ BIT(16)

/* Socket activity mask on listening port */
#define ACTIVE_IN BIT(0)

#define ACTIVE_OUT BIT(1)

#define NS_P_SEC (1000000000ULL)

/* stop complaining about TCP conn retries after a while to avoid flooding logs */
#define RETRY_SHUTUP_COUNT 32

struct log_fwd_args {
	const char *remote_address_file;
	const char *listen_address;
	int listen_port;
};

/*
 * Signal handling
 */

/* Incremented when a signal is detected, triggering the remote logging */
static int glob_do_switch;

static void signal_handler(int signum)
{
	if (signum == SIGUSR1)
		glob_do_switch++;
}

/*
 * Argument parsing
 */

static struct option long_options[] = {
	{"listen-address", required_argument, 0, 'a'},
	{"help", no_argument, 0, 'h'},
	{0, 0, 0, 0}
};

#define GETOPT_STR "a:h"

static __attribute__((noreturn)) void exit_print_usage(const char *app, int ret)
{
	fprintf(ret == EXIT_FAILURE ? stderr : stdout,
		"  usage: %s [options] [remote-address-file] [listen-port]\n"
		"  options:\n"
		"  -h, --help            Print usage\n"
		"  -a, --listen-address  IPv4 or IPv6 address to listen on\n",
		app);
	exit(ret);
}

static void parse_args(int argc, char **argv, struct log_fwd_args *args)
{
	int option_index;
	int c;

	/* Parse command line */
	for (;;) {
		c = getopt_long(argc, argv, GETOPT_STR,
				long_options, &option_index);
		if (c == -1)
			break;
		switch (c) {
		case 'h':
			exit_print_usage(argv[0], EXIT_SUCCESS);
		case 'a':
			args->listen_address = optarg;
			break;
		default:
			exit_print_usage(argv[0], EXIT_FAILURE);
		}
	}

	if (argc - optind != 2)
		exit_print_usage(argv[0], EXIT_FAILURE);

	args->remote_address_file = argv[optind];
	args->listen_port = atoi(argv[optind + 1]);
}

/*
 * Socket operations
 */

static uint64_t get_time_ns(void)
{
	struct timespec ts = {0};

	(void) clock_gettime(CLOCK_MONOTONIC, &ts);

	return (uint64_t)ts.tv_nsec + (uint64_t)(ts.tv_sec) * NS_P_SEC;
}

static int get_socket_activity(int fdin, int fdout, int *active)
{
	fd_set fds;
	struct timeval tv;
	int ret;
	int maxfd = fdin;

	FD_ZERO(&fds);
	FD_SET(fdin, &fds);

	if (fdout >= 0) {
		if (fdout > fdin)
			maxfd = fdout;

		FD_SET(fdout, &fds);
	}

	*active = 0;

	tv.tv_sec = 1;
	tv.tv_usec = 0;

	ret = select(maxfd + 1, &fds, NULL, NULL, &tv);
	if (ret == -1) {
		if (errno == EINTR)
			return 0;

		fprintf(stderr, "select error (%s)\n", strerror(errno));
		return -1;
	}

	if (FD_ISSET(fdin, &fds))
		*active |= ACTIVE_IN;

	if (fdout >= 0)
		if (FD_ISSET(fdout, &fds))
			*active |= ACTIVE_OUT;

	return 0;
}

/* Start up the listening socket: ipv4 or ipv6 */
static int start_listener(int in_port, const char *ip)
{
	union {
		struct sockaddr_in in4;
		struct sockaddr_in6 in6;
	} socka_in;
	union {
		uint32_t ip4_addr;
		struct in6_addr ip6_addr;
	} in_addr;
	int in_af = AF_INET;
	int in_fd;
	int sopt = 1;
	int ret;

	if (ip) {
		if (strstr(ip, ":"))
			in_af = AF_INET6;

		if (inet_pton(in_af, ip, &in_addr) != 1) {
			fprintf(stderr, "inet_pton() failed (%s)\n", strerror(errno));
			return -1;
		}
	} else {
		in_af = AF_INET;
		in_addr.ip4_addr = INADDR_ANY;
	}

	in_fd = socket(in_af, SOCK_DGRAM, 0);
	if (in_fd < 0) {
		fprintf(stderr, "socket() failed (%s)\n", strerror(errno));
		return -1;
	}

	memset(&socka_in, 0, sizeof(socka_in));
	if (in_af == AF_INET) {
		socka_in.in4.sin_family = in_af;
		socka_in.in4.sin_port = htons(in_port);
		socka_in.in4.sin_addr.s_addr = in_addr.ip4_addr;
		ret = bind(in_fd, (struct sockaddr *)&socka_in.in4,
			   sizeof(socka_in.in4));
	} else {
		socka_in.in6.sin6_family = in_af;
		socka_in.in6.sin6_port = htons(in_port);
		memcpy(&socka_in.in6.sin6_addr, &in_addr.ip6_addr,
		       sizeof(socka_in.in6.sin6_addr));
		ret = bind(in_fd, (struct sockaddr *)&socka_in.in4,
			   sizeof(socka_in.in6));
	}

	if (ret < 0) {
		fprintf(stderr, "bind() failed (%s)\n", strerror(errno));
		goto err;
	}

	ret = setsockopt(in_fd, SOL_SOCKET, SO_REUSEADDR, &sopt, sizeof(sopt));
	if (ret < 0) {
		fprintf(stderr, "setsockopt() failed\n");
		goto err;
	}

	return in_fd;
err:
	close(in_fd);
	return -1;
}

static void send_msg(int *out_fd, char *buf, unsigned int buf_len, int use_byte_frame)
{
#define MAX_MSG_LEN 32
	char data[MAX_MSG_LEN + UDP_MAX_SZ] = {0};
	char *d, *send_buf;
	unsigned int written;
	unsigned int to_write;
	unsigned int len = buf_len;
	int ret;

	if (use_byte_frame) {
		/* use the byte frame for TCP */
		if (len >= sizeof(data) - MAX_MSG_LEN)
			len = sizeof(data) - MAX_MSG_LEN;

		/* prepend the byte count / msg_len */
		ret = snprintf(data, MAX_MSG_LEN, "%u ", len);
		if (ret < 0)
			ret = 0;

		d = data + ret;

		memcpy(d, buf, len);
		send_buf = data;
		to_write = len + ret;
	} else {
		send_buf = buf;
		to_write = buf_len;
	}

	written = 0;
	while (1) {
		if (written >= to_write)
			break;

		ret = write((*out_fd), send_buf + written, to_write - written);

		if (ret == -1 && errno == EINTR)
			continue;

		if (ret == -1 || ret == 0) {
			fprintf(stderr, "remote server closed\n");

			close(*out_fd);

			*out_fd = -1;
			return;
		}

		written += ret;
	}

	return;
}

/* Start up the sending socket: ipv4 or ipv6 */
static int start_sender(const char *address_file, const char *default_port, int tcp,
			int quiet)
{
	char data[ADDRESS_FILE_MAX] = {'\0'};
	const char token = '%';
	char *ip_str = NULL;
	char *dev_str = NULL;
	char *port_str = NULL;
	union {
		struct sockaddr_in in4;
		struct sockaddr_in6 in6;
	} socka_in;
	union {
		uint32_t ip4_addr;
		struct in6_addr ip6_addr;
	} out_addr;
	int out_port;
	int out_af = AF_INET;
	int fd;
	int out_fd;
	int ret;
	int i;

	/* We expect the address file to be in the following format:
	 * [[[<addr>]%<netdev>]%port]
	 */
	if (!quiet)
		printf("reading address file: %s\n", address_file);

	fd = open(address_file, O_RDONLY);
	if (fd < 0) {
		if (!quiet)
			fprintf(stderr, "open() failed (%s)\n", strerror(errno));
		return -1;
	}

	/* read less than the buffer to always leave space for final NULL */
	ret = read(fd, data, ADDRESS_FILE_MAX - 1);
	if (ret < 0) {
		if (!quiet)
			fprintf(stderr, "read() failed (%s)\n", strerror(errno));
		return -1;
	}

	close(fd);

	ip_str = data;
	for (i = 0; i < ret; i++) {
		if (data[i] == '\n' || data[i] == '\r')
			data[i] = '\0';

		if (data[i] != token)
			continue;

		data[i] = '\0';

		if (!dev_str)
			dev_str = data + i + 1;
		else if (!port_str)
			port_str = data + i + 1;
	}

	if (strstr(ip_str, ":"))
		out_af = AF_INET6;

	out_port = atoi(port_str ? port_str : default_port);

	ret = inet_pton(out_af, ip_str, &out_addr);
	if (ret == -1) {
		if (!quiet)
			fprintf(stderr, "inet_pton() failed (%s)\n", strerror(errno));
		return -1;
	}

	if (!quiet)
		printf("connecting to %s[%d].%s (%s)\n",
		       ip_str, out_port, dev_str ? dev_str : "any",
		       tcp ? "tcp" : "udp");

	if (ret == 0) {
		if (!quiet)
			fprintf(stderr, "inet_pton() failed invalid address (%s)\n", ip_str);
		return -1;
	}

	out_fd = socket(out_af, tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
	if (out_fd < 0) {
		if (!quiet)
			fprintf(stderr, "socket() failed (%s)\n", strerror(errno));
		return -1;
	}

	if (dev_str) {
		struct ifreq ifr;

		snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", dev_str);

		ret = setsockopt(out_fd, SOL_SOCKET, SO_BINDTODEVICE,
				 (void *)&ifr, sizeof(ifr));
		if (ret < 0) {
			if (!quiet)
				fprintf(stderr, "setsockopt() failed (%s)\n", strerror(errno));
			close(out_fd);
			return -1;
		}
	}

	memset(&socka_in, 0, sizeof(socka_in));
	if (out_af == AF_INET) {
		socka_in.in4.sin_family = out_af;
		socka_in.in4.sin_port = htons(out_port);
		socka_in.in4.sin_addr.s_addr = out_addr.ip4_addr;
		ret = connect(out_fd, (struct sockaddr *)&socka_in,
			      sizeof(socka_in.in4));
	} else {
		socka_in.in6.sin6_family = out_af;
		socka_in.in6.sin6_port = htons(out_port);
		memcpy(&socka_in.in6.sin6_addr, &out_addr.ip6_addr,
		       sizeof(socka_in.in6.sin6_addr));
		ret = connect(out_fd, (struct sockaddr *)&socka_in,
			      sizeof(socka_in.in6));
	}

	if (ret < 0) {
		close(out_fd);
		if (!quiet)
			fprintf(stderr, "connect() failed (%s)\n", strerror(errno));
		return -1;
	}

	return out_fd;
}

static void handle_activity(int in_fd, int *out_fd, int fallback_fd)
{
	char data[UDP_MAX_SZ];
	int ret;

	ret = read(in_fd, data, UDP_MAX_SZ);
	if (ret < 0) {
		if (errno == EINTR)
			return;

		fprintf(stderr, "read() failed (%s)\n", strerror(errno));
		return;
	}

	/* Dump the messages if we haven't triggered the remote connection */
	if ((*out_fd) < 0) {
		send_msg(&fallback_fd, data, ret, 0);
		return;
	}

	send_msg(out_fd, data, ret, 1);
}

/*
 * Main
 */

int main(int argc, char **argv)
{
	struct log_fwd_args args = {0};
	uint64_t ctime_ns = 0;
	uint64_t last_connect_ns = 0;
	uint64_t retry_connect_ns = NS_P_SEC * 2ULL;
	int in_fd;
	int out_fd = -1;
	int fallback_fd = -1;
	int activity;
	int retries = 0;
	int ret;

	signal(SIGUSR1, signal_handler);
	signal(SIGUSR2, signal_handler);

	parse_args(argc, argv, &args);

	printf("listening on %s%s%d\n",
	       args.listen_address ? args.listen_address : "",
	       args.listen_address ? ":" : "",
	       args.listen_port);
	in_fd = start_listener(args.listen_port, args.listen_address);
	if (in_fd < 0)
		return EXIT_FAILURE;

	printf("awaiting log redirect signal, file %s\n",
	       args.remote_address_file);

	while (1) {
		ret = get_socket_activity(in_fd, out_fd, &activity);
		if (ret < 0)
			return EXIT_FAILURE;

		if (activity & ACTIVE_OUT) {
			fprintf(stderr, "remote server closed\n");
			close(out_fd);
			out_fd = -1;
		}

		if (activity & ACTIVE_IN)
			handle_activity(in_fd, &out_fd, fallback_fd);

		if (out_fd >= 0)
			continue;

		/* try to (re)connect */

		if (!glob_do_switch) /* remote logging not triggered */
			continue;

		ctime_ns = get_time_ns();

		/* rate limit reconnects */
		if (last_connect_ns &&
		    ctime_ns - last_connect_ns < retry_connect_ns)
			continue;

		if (fallback_fd == -1)
			fallback_fd = start_sender(args.remote_address_file, argv[2], 0, 0);

		last_connect_ns = ctime_ns;

		out_fd = start_sender(args.remote_address_file, argv[2], 1,
					retries >= RETRY_SHUTUP_COUNT);
		if (out_fd < 0) {
			if (retries < RETRY_SHUTUP_COUNT)
				fprintf(stderr, "failed to start sender\n");
			retries += 1;
		} else {
			retries = 0;
		}
	}
}
