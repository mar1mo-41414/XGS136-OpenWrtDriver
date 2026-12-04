#include <sys/types.h>
#include <sys/mman.h>
#include <sys/sysinfo.h>
#include <time.h>
#include <string.h>
#include <stdio.h>
#include "xgs_reg.h"
#include "xgs_health.h"
#include "xgs_eeprom.h"

#define BUFFLEN 51

/*
 * npu_read_free_ram
 * Reads the amount of free RAM on the NPU via Linux sysinfo facilities
 *
 * Params:
 * buff (char *): pointer to string buffer
 * bufflen (int): length of buff
 *
 * Return:
 * 0 on success, -1 on failure
 *
 * Outputs:
 * ret populated with string containing amount of memory available.
 * Basically the MemAvailable line in /proc/meminfo without the
 * "MemAvailable:" part and the spaces in front of the actual value.
 */
int npu_read_free_ram(char *ret, int retlen)
{
	FILE *meminfo;
	char buff[BUFFLEN];
	char *start;
	char *frc;

	meminfo = fopen("/proc/meminfo", "r");
	if (!meminfo)
		return -1;

	// Read 3rd line for Available Memory (implementation assumption)
	frc = fgets(buff, BUFFLEN, meminfo);
	if (!frc) {
		fclose(meminfo);
		return -1;
	}
	frc = fgets(buff, BUFFLEN, meminfo);
	if (!frc) {
		fclose(meminfo);
		return -1;
	}
	memset(buff, '\0', BUFFLEN);
	frc = fgets(buff, BUFFLEN, meminfo);
	if (!frc) {
		fclose(meminfo);
		return -1;
	}
	fclose(meminfo);
	start = buff + 13;
	// Trim off spaces between "MemAvailable:" and value
	while ((unsigned char)*start == ' ')
		start++;
	// error: nothing after "MemAvailable:"
	if (*start == '\0')
		return -1;
	strncpy(ret, start, retlen);
	ret[retlen - 1] = '\0';
	return 0;
}

// Global handle to SMBus 1 on Octeon TX1
struct xgs_eeprom_handle *pacbus;

/*
 * tx1_open_pac_bus
 * Initializes the global pacbus I2C bus handle
 *
 * Outputs:
 * @return 0 on success
 * @return -1 on failure
 */
int tx1_open_pac_bus()
{
	pacbus = xgs_eeprom_open(1, 8, 0x10);
	if (!pacbus)
		return -1;

	return 0;
}

// Close global pacbus handle
void tx1_close_pac_bus()
{
	xgs_eeprom_close(pacbus);
}
