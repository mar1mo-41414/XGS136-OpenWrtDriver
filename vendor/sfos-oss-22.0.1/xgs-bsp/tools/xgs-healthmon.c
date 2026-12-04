/*
 * xgs-healthmon.c
 * Implements XGS NPU health monitor daemon
 *
 * ----------------------------------------
 * Copyright 2020 Sophos
 * ----------------------------------------
 */

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <fcntl.h>
#include <syslog.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>

#include "xgs_health.h"
#include "xgs_platform.h"
#include "xgs_eeprom.h"
#include "xgs_reg.h"

#define BUFFSIZE 31
#define INPUT_MAX 81
#define BIT(bit) (1 << (bit))

// Global variables
int is_daemon;
int sleep_duration = 30;
int fs_check_sleep_duration = 60;

const uint64_t bgx3_spu0_br_status2_addr = 0x000087e0e3010038;
const uint64_t latched_lock = BIT(15);
const uint64_t latched_ber = BIT(14);
int cn83xx_soho_link;
int cn83xx_soho_mes;

void print_help()
{
	printf("xgs-healthmond: Health monitoring daemon for Sophos XGS platforms\n");
	printf("Usage: xgs-healthmond [-s] [-f <file>]\n");
	printf("Arguments:\n\t-s: snapshot mode - program will not run as a daemon.\n");
	printf("Instead it will perform one reading then terminate, writing all output\n");
	printf("to standard output\n");
	printf("\n\t-f <file>: Specify configuration file. Default: /etc/sophos/xgs-healthmond.conf\n");
}

// Utility function: prints a string to syslog if process is daemon, or stdout if not
void print_output(int prio, const char *s, ...)
{
	va_list args;

	if (is_daemon) {
		va_start(args, s);
		vsyslog(prio, s, args);
		va_end(args);
	} else {
		if (prio == LOG_INFO)
			printf("INFO: ");
		else if (prio == LOG_ERR)
			printf("ERROR: ");
		else
			printf("WARNING: ");
		va_start(args, s);
		vprintf(s, args);
		va_end(args);
		printf("\n");
	}
}

void cn83xx_soho_setup(void)
{
	const char *partno;
	struct xgs_plt_handle *xph = NULL;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto exit;
	partno = xgs_plt_me_get(xph, "assembly.partno");
	if (!partno)
		goto exit;
	if (strncmp(partno, "AMDA0202", 8))
		goto exit;
	cn83xx_soho_link = 1;
exit:
	if (xph)
		xgs_plt_close(xph);
}

void cn83xx_soho_link_check(void)
{
	uint64_t tmp;

	if (!cn83xx_soho_link)
		return;

	tx_csr_read8_by_paddr(bgx3_spu0_br_status2_addr, &tmp);
	if (tmp & latched_ber) {
		if (cn83xx_soho_mes >= 2)
			print_output(LOG_ERR, "SOHO switch BP high BER event detected.");
		tx_csr_write8_by_paddr(bgx3_spu0_br_status2_addr, latched_ber);
	}
	if (!(tmp & latched_lock)) {
		if (cn83xx_soho_mes >= 2)
			print_output(LOG_ERR, "SOHO switch BP link down event detected.");
		tx_csr_write8_by_paddr(bgx3_spu0_br_status2_addr, latched_lock);
	} else {
		if (cn83xx_soho_mes < 3)
			cn83xx_soho_mes++;
	}
}

// Close handles and log files
void cleanup()
{
	if (is_daemon)
		closelog();
}

// Signal handler for terminating signals e.g. SIGINT, SIGTERM
void terminate_on_sig(int sig)
{
	print_output(LOG_INFO, "HEALTHMON: Stopping daemon with sig %d", sig);

	cleanup();

	signal(sig, SIG_DFL);
	raise(sig);
}

// Helper function to assign values to known config variables
void parse_arg(char *name, char *value)
{
	long interval;

	// get general read interval
	if (strncmp(name, "read_interval", sizeof("read_interval")) == 0) {
		interval = strtol(value, NULL, 0);
		if (interval < 1) {
			print_output(LOG_ERR, "Invalid value of read_interval: %u. Using default", interval);
		} else {
			sleep_duration = (int)interval;
			print_output(LOG_INFO, "Sleep duration = %d", sleep_duration);
		}
	}
	// get file system free space check interval
	if (strncmp(name, "free_space_check_interval", sizeof("free_space_check_interval")) == 0) {
		interval = strtol(value, NULL, 0);
		if (interval < 1) {
			print_output(LOG_ERR, "Invalid value of free_space_check_interval. Using default");
		} else {
			fs_check_sleep_duration = (int)interval;
			print_output(LOG_INFO, "Checking filesystem free space every %d seconds", fs_check_sleep_duration);
		}
	}
}

/*
 * read_conf
 * Read configuration file for global settings
 * Params:
 * filename: name of configuration file
 * Outputs:
 * Return -1 on file open failure
 */
int read_conf(char *filename)
{
	FILE *conf_file;
	int e;
	char input[INPUT_MAX];
	char *argname;
	char *argval;

	conf_file = fopen(filename, "r");
	if (!conf_file) {
		e = errno;
		print_output(LOG_ERR, "ERROR: Could not open config file %s: %d. Using defaults", filename, e);
		return -1;
	}

	while (fgets(input, INPUT_MAX, conf_file)) {
		// skip empty and comment lines
		if (strlen(input) == 0)
			continue;
		if (input[0] == '#')
			continue;
		if (input[0] == '\n')
			continue;
		//tokenize based on delimiter ':'
		argname = strtok(input, ":");
		argval = strtok(NULL, ":");
		parse_arg(argname, argval);
	}

	fclose(conf_file);
	return 0;
}

void daemonize()
{
	int rc;
	pid_t pid;
	int f;

	pid = fork();
	if (pid < 0)
		exit(EXIT_FAILURE);
	if (pid > 0)
		exit(EXIT_SUCCESS);

	if (setsid() < 0)
		exit(EXIT_FAILURE);

	// set up signal handlers
	signal(SIGCHLD, SIG_IGN);
	signal(SIGHUP, SIG_IGN);

	pid = fork();
	if (pid < 0)
		exit(EXIT_FAILURE);
	if (pid > 0)
		exit(EXIT_SUCCESS);

	umask(027);

	rc = chdir("/");
	if (rc < -1)
		exit(EXIT_FAILURE);

	for (f = sysconf(_SC_OPEN_MAX); f >= 0; f--)
		close(f);

	openlog("xgs-healthmond", LOG_PID, LOG_LOCAL6);
}

void read_free_space(int force_print)
{
	struct statfs stf;
	unsigned long free_bytes;
	static unsigned long last_free_bytes;
	double free_mbytes;

	// query file system info at root
	if (statfs("/", &stf)) {
		// error
		print_output(LOG_ERR, "FS: Could not query filesystem information on /");
		return;
	}
	free_bytes = (unsigned long)(stf.f_bfree) * (unsigned long)(stf.f_bsize);
	if (free_bytes != last_free_bytes || force_print) {
		free_mbytes = (double)(free_bytes) / (1 << 20);
		print_output(LOG_INFO, "FREE SPACE: %g MB", free_mbytes);
		last_free_bytes = free_bytes;
	}
}

// Read and print firmware versions on the NPU
void read_npu_fw_version()
{
	FILE *verfile;
	char input[25];

	// Read version-rootfs
	verfile = fopen("/etc/sophos/version-rootfs", "r");
	if (!verfile) {
		print_output(LOG_ERR, "No file /etc/sophos/version-rootfs. NPU filesystem install is incomplete or corrupted.");
	} else {
		if (!fgets(input, 25, verfile))
			print_output(LOG_ERR, "No readable value in /etc/sophos/version-rootfs");
		else
			print_output(LOG_INFO, "NPU rootfs version: %s", input);
		fclose(verfile);
	}

	// Read SF version
	verfile = fopen("/etc/sfversion", "r");
	if (!verfile) {
		print_output(LOG_ERR, "No file /etc/sfversion");
	} else {
		if (!fgets(input, 25, verfile))
			print_output(LOG_ERR, "No readable value in /etc/sfversion");
		else
			print_output(LOG_INFO, "NPU SF version: %s", input);
		fclose(verfile);
	}
}

// read_free_ram
// calls the xgs-health npu_read_free_ram API to get free RAM on NPU
void read_free_ram(int force_print)
{
	char buffer[BUFFSIZE];
	long value;
	static long last_value;
	int count;

	int ret = npu_read_free_ram(buffer, BUFFSIZE);

	if (ret) {
		print_output(LOG_ERR, "RAM: Error reading NPU /proc/meminfo");
	} else {
		count = sscanf(buffer, "%ld kB", &value);
		if (count != 1) {
			print_output(LOG_ERR, "RAM: Error reading NPU /proc/meminfo");
		} else if (last_value > value + 5000 ||
			   value > last_value + 5000 ||
			   force_print) {
			print_output(LOG_INFO, "FREE RAM: %s", buffer);
			last_value = value;
		}
	}
}

int main(int argc, char **argv)
{
	char *conf_name = "/etc/sophos/xgs-healthmond.conf";
	int c;
	int fs_check_mult;
	int fs_check_count;
	int force_print = 0;
	int fp_count = 0;
	int fp_limit = 0;

	is_daemon = 1;

	// parse args
	opterr = 0;
	while ((c = getopt(argc, argv, "shf:")) != -1) {
		switch (c) {
		// option S for snapshot mode: don't run as daemon
		case 's':
			is_daemon = 0;
			break;
		case 'h':
			print_help();
			return EXIT_SUCCESS;
		case 'f':
			conf_name = optarg;
			break;
		default:
			print_help();
			return EXIT_FAILURE;
		}
	}

	// convert to daemon process if not doing snapshot
	if (is_daemon)
		daemonize();
	else
		print_output(LOG_INFO, "Running in snapshot mode\n");

	// register signal handlers
	signal(SIGINT, terminate_on_sig);
	signal(SIGTERM, terminate_on_sig);

	// Read config file
	read_conf(conf_name);

	// setup
	fs_check_mult = fs_check_sleep_duration / sleep_duration;
	fs_check_count = 0;

	// Read NPU versions at startup
	read_npu_fw_version();
	xgs_reg_init();
	cn83xx_soho_setup();
	fp_limit = 43200 / sleep_duration;

	// main loop
	do {
		// Force printing about twice a day
		force_print = 0;
		fp_count++;
		if (fp_count >= fp_limit) {
			force_print = 1;
			fp_count = 0;
		}
		if (!is_daemon)
			force_print = 1;

		// Read free RAM
		read_free_ram(force_print);

		if (fs_check_count == 0 || force_print)
			read_free_space(force_print);

		cn83xx_soho_link_check();

		// Sleep until next poll
		if (is_daemon) {
			sleep(sleep_duration);
			fs_check_count += 1;
			fs_check_count = fs_check_count % fs_check_mult;
		}
	} while (is_daemon);

	// non-daemon cleanup
	cleanup();
	xgs_reg_close();
	return EXIT_SUCCESS;
}
