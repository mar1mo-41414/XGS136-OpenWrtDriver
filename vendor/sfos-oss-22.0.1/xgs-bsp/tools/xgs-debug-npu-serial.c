/*
 * Copyright Sophos 2022
 */

#define _GNU_SOURCE 1
#include <errno.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <getopt.h>

static void usage(const char *program)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Options:\n"
	       "  -1           Change to boot from partition 1.\n"
	       "  -2           Change to boot from partition 2.\n"
	       "  -3           Change to boot from partition 3.\n"
	       "  -d           Turn on command debugging.\n"
	       "  -v           Print version information.\n"
	       "  -h           Display this help information.\n"
	       "\n"
	       , program);
}

#define MAX_READ (4096)
int serial_fd = -1;
char serial_buffer[MAX_READ + 1];
char serial_write_buffer[MAX_READ];
int debug_opt;

int open_npu_serial(void)
{
	int rc;
	struct termios termios_s;

	serial_fd = open("/dev/ttyS2", O_RDWR | O_DSYNC | O_NOCTTY);
	if (serial_fd < 0) {
		fprintf(stderr, "Could not open serial port %s\n", strerror(errno));
		goto errexit;
	}
	rc = tcgetattr(serial_fd, &termios_s);
	if (rc < 0) {
		fprintf(stderr, "Error getting serial port attributes %s\n", strerror(errno));
		goto errexit;
	}
	rc = cfsetspeed(&termios_s, B115200);
	if (rc < 0) {
		fprintf(stderr, "Error with setting baud rate %s\n", strerror(errno));
		goto errexit;
	}
	termios_s.c_lflag &= ~(ECHO | ICANON);
	termios_s.c_cc[VMIN] = 255;
	termios_s.c_cc[VTIME] = 9;
	rc = tcsetattr(serial_fd, TCSANOW, &termios_s);
	if (rc < 0) {
		fprintf(stderr, "Error with setting attributes %s\n", strerror(errno));
		goto errexit;
	}
	goto exit;

errexit:
	return -1;
exit:
	return 0;
}

int get_prompt(void)
{
	int rc;
	int prompt_found = 0;
	fd_set set;
	struct timeval timeout;
	struct timespec tp;
	long seconds;
	char *cr = "\r";
	char *root = "root\r";
	char *boot = "boot\r";
	char *strfound;

	clock_gettime(CLOCK_MONOTONIC, &tp);
	seconds = tp.tv_sec;
	memset(&timeout, 0, sizeof(struct timeval));
	FD_ZERO(&set);
	FD_SET(serial_fd, &set);
	timeout.tv_sec = 4;

	rc = TEMP_FAILURE_RETRY(select(FD_SETSIZE, &set, NULL, NULL, &timeout));
	if (rc < 0) {
		fprintf(stderr, "Error with select %s\n", strerror(errno));
		goto errexit;
	}
	if (!rc) {
		/* Kick the serial port with an "enter" */
		rc = write(serial_fd, cr, 1);
		if (rc < 0) {
			fprintf(stderr, "Error with write %s\n", strerror(errno));
			goto errexit;
		}
	}

	while (!prompt_found) {
		memset(&timeout, 0, sizeof(struct timeval));
		FD_ZERO(&set);
		FD_SET(serial_fd, &set);
		timeout.tv_sec = 1;

		rc = TEMP_FAILURE_RETRY(select(FD_SETSIZE, &set, NULL, NULL, &timeout));
		if (rc < 0) {
			fprintf(stderr, "Error with select %s\n", strerror(errno));
			goto errexit;
		}
		if (!rc) {
			/* Kick the serial port with an "enter" */
			rc = write(serial_fd, cr, 1);
			if (rc < 0) {
				fprintf(stderr, "Error with write %s\n", strerror(errno));
				goto errexit;
			}
			clock_gettime(CLOCK_MONOTONIC, &tp);
			if ((seconds + 15) < tp.tv_sec) {
				fprintf(stderr, "It looks like the NPU is hung. No response in 15 seconds.\n");
				goto errexit;
			}
			continue;
		}
		seconds = tp.tv_sec;
		rc = read(serial_fd, serial_buffer, MAX_READ);
		if (rc < 0) {
			fprintf(stderr, "Error with read %s\n", strerror(errno));
			goto errexit;
		}
		serial_buffer[rc] = 0;
		strfound = strstr(serial_buffer, "~#");
		if (strfound)
			goto exit;
		strfound = strstr(serial_buffer, "marvell login:");
		if (strfound) {
			rc = write(serial_fd, root, 5);
			if (rc < 0) {
				fprintf(stderr, "Error with write %s\n", strerror(errno));
				goto errexit;
			}
		}
		strfound = strstr(serial_buffer, "Marvell>>");
		if (strfound) {
			rc = write(serial_fd, boot, 5);
			if (rc < 0) {
				fprintf(stderr, "Error with write %s\n", strerror(errno));
				goto errexit;
			}
		}
	}

errexit:
	return -1;
exit:
	return 0;
}

void buffer_dump(char *buf)
{
	int i;
	int len;

	len = strlen(buf);
	printf("CC ->|");
	for (i = 0; i < len; i++) {
		printf(" %2.2x", buf[i]);
		if (buf[i] >= 32 && buf[i] < 127)
			printf(" %c", buf[i]);
		else
			printf("  ");
	}
	printf("|<-\n");
}

int linux_command(char *command, int tov, int display_output)
{
	int rc = 0;
	int prompt_found = 0;
	fd_set set;
	struct timeval timeout;
	char *return_code = "echo $?\r";
	char *strfound;

	/* Send the command */
	snprintf(serial_write_buffer, sizeof(serial_write_buffer), "%s\r", command);
	rc = write(serial_fd, serial_write_buffer, strlen(serial_write_buffer));
	if (rc < 0) {
		fprintf(stderr, "Error with write %s\n", strerror(errno));
		goto errexit;
	}
	while (!prompt_found) {
		memset(&timeout, 0, sizeof(struct timeval));
		FD_ZERO(&set);
		FD_SET(serial_fd, &set);
		timeout.tv_sec = tov;

		rc = TEMP_FAILURE_RETRY(select(FD_SETSIZE, &set, NULL, NULL, &timeout));
		if (rc < 0) {
			fprintf(stderr, "Error with select %s\n", strerror(errno));
			goto errexit;
		}
		if (!rc) {
			fprintf(stderr, "Command timed out\n");
			goto errexit;
		}
		rc = read(serial_fd, serial_buffer, MAX_READ);
		if (rc < 0) {
			fprintf(stderr, "Error with read %s\n", strerror(errno));
			goto errexit;
		}
		serial_buffer[rc] = 0;
		if (display_output)
			printf("%s\n", serial_buffer);
		strfound = strstr(serial_buffer, "~#");
		if (!strfound)
			continue;
		rc = write(serial_fd, return_code, strlen(return_code));
		if (rc < 0) {
			fprintf(stderr, "Error with write %s\n", strerror(errno));
			goto errexit;
		}
		memset(&timeout, 0, sizeof(struct timeval));
		FD_ZERO(&set);
		FD_SET(serial_fd, &set);
		timeout.tv_sec = 1;
		rc = TEMP_FAILURE_RETRY(select(FD_SETSIZE, &set, NULL, NULL, &timeout));
		if (rc < 0) {
			fprintf(stderr, "Error with select %s\n", strerror(errno));
			goto errexit;
		}
		if (!rc) {
			fprintf(stderr, "Command timed out to get return code\n");
			goto errexit;
		}
		rc = read(serial_fd, serial_buffer, MAX_READ);
		if (rc < 0) {
			fprintf(stderr, "Error with read of command return code %s\n", strerror(errno));
			goto errexit;
		}
		serial_buffer[rc] = 0;
		strfound = serial_buffer + 7;
		if (*strfound == 0x0d)
			strfound++;
		if (*strfound == 0x0a)
			strfound++;
		errno = 0;
		rc = strtol(strfound, NULL, 10);
		if (errno) {
			fprintf(stderr, "Error with conversion of command return code for %s %s %s\n",
				command, strfound, strerror(errno));
			goto errexit;
		}
		if (debug_opt)
			printf("command |%s| rc %d\n", command, rc);
		goto exit;
	}

errexit:
	return -1;
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc = 0;
	int boot_part;
	int part1_mism = 0;
	int part2_mism = 0;
	int part3_mism = 0;
	int opt1 = 0;
	int opt2 = 0;
	int opt3 = 0;
	int versions_opt = 0;
	int c;
	int longindex;
	const char *program = argv[0];
	struct option options[] = {
		{ "help",         0, NULL, 'h' },
		{ "part1",        0, NULL, '1' },
		{ "part2",        0, NULL, '2' },
		{ "part3",        0, NULL, '3' },
		{ "versions",     0, NULL, 'v' },
		{ "debug",        0, NULL, 'd' },
	};

	while ((c = getopt_long(argc, argv, "123dv", options, &longindex)) != -1) {
		switch (c) {
		case '1':
			opt1 = 1;
			break;
		case '2':
			opt2 = 1;
			break;
		case '3':
			opt3 = 1;
			break;
		case 'd':
			debug_opt = 1;
			break;
		case 'v':
			versions_opt = 1;
			break;
		case 'h':
			usage(program);
			goto exit;
		default:
			usage(program);
			rc = -1;
			goto exit;
		}
	}

	if ((opt1 + opt2 + opt3) > 1) {
		fprintf(stderr, "You can only use one of -1, -2, -3 or -v\n");
		rc = -1;
		goto exit;
	}

	rc = open_npu_serial();
	if (rc < 0) {
		fprintf(stderr, "Error with open_npu_serial\n");
		goto exit;
	}
	rc = get_prompt();
	if (rc < 0) {
		fprintf(stderr, "Error with get_prompt\n");
		goto exit;
	}
	rc = linux_command("export TERM=", 2, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	if (opt1) {
		rc = linux_command("xgs-rootfs-set-boot.sh 1", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 1\n");
		goto exit;
	}
	if (opt2) {
		rc = linux_command("xgs-rootfs-set-boot.sh 2", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 2\n");
		goto exit;
	}
	if (opt3) {
		rc = linux_command("xgs-rootfs-set-boot.sh 3", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 3\n");
		goto exit;
	}
	if (versions_opt) {
		rc = linux_command("strings /dev/mtd0 | grep \"U-Boot 20\" | head -n1", 30, 1);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("cat /etc/sophos/version-sdk", 2, 1);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("cat /etc/sophos/version-rootfs", 2, 1);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		goto exit;
	}

	rc = linux_command("export BOOT_PART=`lsblk -l | grep '/$' | cut -d'p' -f2 | cut -d' ' -f1`", 2, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	rc = linux_command("[ $BOOT_PART -eq 1 ]", 2, 0);
	if (!rc)
		boot_part = 1;
	rc = linux_command("[ $BOOT_PART -eq 2 ]", 2, 0);
	if (!rc)
		boot_part = 2;
	rc = linux_command("[ $BOOT_PART -eq 3 ]", 2, 0);
	if (!rc)
		boot_part = 3;
	printf("Current boot partition is %d\n", boot_part);
	rc = linux_command("export BOOT_BLK=`lsblk -l | grep '/$' | cut -d'p' -f1 | cut -d'k' -f2`", 2, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	/* remove the file that lets SFOS know it's a SFOS rootfs */
	rc = linux_command("xgs-remount.sh rw; rm -f /etc/sfversion; sync; xgs-remount.sh ro", 2, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	if (boot_part != 1) {
		rc = linux_command("mkdir /tmp/mnt1; mount /dev/mmcblk${BOOT_BLK}p1 /tmp/mnt1", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("export SDK_VER1=`cat /tmp/mnt1/etc/sophos/version-sdk | sed s/SDK-// | sed s/SDK// | sed s/PR//`", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}
	if (boot_part != 2) {
		rc = linux_command("mkdir /tmp/mnt2; mount /dev/mmcblk${BOOT_BLK}p2 /tmp/mnt2", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("rm -f /tmp/mnt2/etc/sfversion; sync", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("export SDK_VER2=`cat /tmp/mnt2/etc/sophos/version-sdk | sed s/SDK-// | sed s/SDK// | sed s/PR//`", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}
	if (boot_part != 3) {
		rc = linux_command("mkdir /tmp/mnt3; mount /dev/mmcblk${BOOT_BLK}p3 /tmp/mnt3", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("rm -f /tmp/mnt3/etc/sfversion; sync", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		rc = linux_command("export SDK_VER3=`cat /tmp/mnt3/etc/sophos/version-sdk | sed s/SDK-// | sed s/SDK// | sed s/PR//`", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}
	rc = linux_command("export UBOOT_VER=`strings /dev/mtd0 | grep \"U-Boot 20\" | head -n1`", 30, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	rc = linux_command("export SDK_VER${BOOT_PART}=`cat /etc/sophos/version-sdk | sed s/SDK-// | sed s/SDK// | sed s/PR//`", 2, 0);
	if (rc) {
		fprintf(stderr, "Error with linux_command %d\n", rc);
		goto exit;
	}
	rc = linux_command("echo ${UBOOT_VER} | grep ${SDK_VER1} >/dev/null 2>&1", 2, 0);
	if (rc) {
		part1_mism = 1;
		printf("U-Boot/SDK mismatch on partition 1\n");
	}
	rc = linux_command("echo ${UBOOT_VER} | grep ${SDK_VER2} >/dev/null 2>&1", 2, 0);
	if (rc) {
		part2_mism = 1;
		printf("U-Boot/SDK mismatch on partition 2\n");
	}
	rc = linux_command("echo ${UBOOT_VER} | grep ${SDK_VER3} >/dev/null 2>&1", 2, 0);
	if (rc) {
		part3_mism = 1;
		printf("U-Boot/SDK mismatch on partition 3\n");
	}
	if (!part1_mism) {
		rc = linux_command("xgs-rootfs-set-boot.sh 1", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 1\n");
	} else if (!part2_mism && boot_part == 3) {
		rc = linux_command("xgs-rootfs-set-boot.sh 2", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 2\n");
	} else if (!part3_mism && boot_part == 2) {
		rc = linux_command("xgs-rootfs-set-boot.sh 3", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
		printf("Switched to boot from partition 3\n");
	}

	/* unmount everything */
	if (boot_part != 1) {
		rc = linux_command("sync; umount /tmp/mnt1", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}
	if (boot_part != 2) {
		rc = linux_command("sync; umount /tmp/mnt2", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}
	if (boot_part != 3) {
		rc = linux_command("sync; umount /tmp/mnt3", 2, 0);
		if (rc) {
			fprintf(stderr, "Error with linux_command %d\n", rc);
			goto exit;
		}
	}

exit:
	if (serial_fd >= 0)
		close(serial_fd);
	if (rc < 0)
		exit(EXIT_FAILURE);
	else
		exit(EXIT_SUCCESS);
}
