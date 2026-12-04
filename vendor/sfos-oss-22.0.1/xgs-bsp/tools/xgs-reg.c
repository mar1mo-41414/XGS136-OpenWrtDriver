#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>

#include "xgs_reg.h"
#include "xgs_platform.h"

void print_help()
{
	printf("xgs-reg\n");
	printf("Read, write, and print register on the NPU in Sophos XGS systems\n\n");
	printf("Usage: xgs-reg [-blh] <address> [write value]\n");
	printf("Param: address - 64-bit register physical address\n");
	printf("Param (optional): value - the value to write to the register\n");
	printf("The -l (lowercase L) option will read/write 8 bytes instead of 4 to access 64-bit registers\n");
	printf("The -b option will readback and verify on a write\n");
}

int main(int argc, char **argv)
{
	int c;
	int rc;
	int ret;
	int long_reg;
	int is_write;
	uint64_t addr;
	uint32_t reg32;
	uint32_t write32 = 0;
	uint64_t reg64 = 0;
	uint64_t write64;
	const char *devicename;
	enum npu_class npu_type;
	int readback_opt = 0;
	struct xgs_plt_handle *plt;

	if (argc < 2) {
		print_help();
		return EXIT_FAILURE;
	}

	long_reg = 0;
	is_write = 0;
	ret = EXIT_SUCCESS;

	// really basic argument parsing
	while ((c = getopt(argc, argv, "blh")) != -1) {
		switch (c) {
		case 'b':
			readback_opt = 1;
			break;
		case 'l':
			long_reg = 1;
			break;
		case 'h':
			print_help();
			return EXIT_SUCCESS;
		default:
			print_help();
			return EXIT_FAILURE;
		}
	}

	// Check for missing address argument
	if (optind >= argc) {
		print_help();
		return EXIT_FAILURE;
	}

	// Get address
	addr = strtoul(argv[optind], NULL, 0);
	// check for write value
	optind += 1;
	if (optind < argc) {
		is_write = 1;
		write64 = strtoul(argv[optind], NULL, 0);
		if (!long_reg)
			write32 = (uint32_t)write64;
	}

	// check platform db to get NPU device0 name
	plt = xgs_plt_open(O_RDONLY);
	if (!plt) {
		printf("Error: XGS platform database");
		return EXIT_FAILURE;
	}
	devicename = xgs_plt_get(plt, "npu0.device0");
	if (!devicename) {
		printf("Error: No NPU device name\n");
		xgs_plt_close(plt);
		return EXIT_FAILURE;
	}

	// select npu type from devicename string
	if (!strncmp(devicename, "CN96", 4) || !strncmp(devicename, "CN92", 4)) {
		npu_type = TX96XX;
	} else if (!strncmp(devicename, "CN98", 4)) {
		npu_type = TX98XX;
	} else if (!strncmp(devicename, "CN83", 4)) {
		npu_type = TX83XX;
	} else if (!strncmp(devicename, "CN91", 4)) {
		npu_type = CN913X;
	} else {
		printf("Error: Invalid NPU name %s", devicename);
		xgs_plt_close(plt);
		return EXIT_FAILURE;
	}
	xgs_plt_close(plt);

	// Setup
	rc = xgs_reg_init();
	if (rc) {
		printf("Error: xgs_reg library init\n");
		return EXIT_FAILURE;
	}

	if (npu_type == CN913X) {
		printf("xgs-reg does not support Armada/CN91XX platforms\n");
	} else {
		// Octeon TX-based platforms
		if (is_write) {
			//perform appropriately-sized write
			if (long_reg)
				rc = tx_csr_write8_by_paddr(addr, write64);
			else
				rc = tx_csr_write4_by_paddr(addr, write32);
			if (rc) {
				printf("Error: Could not write to 0x%lx\n", addr);
				ret = EXIT_FAILURE;
				goto exit;
			}
		}
		if (!is_write || readback_opt) {
			// Read (or read back) register
			if (long_reg)
				rc = tx_csr_read8_by_paddr(addr, &reg64);
			else
				rc = tx_csr_read4_by_paddr(addr, &reg32);
			if (rc) {
				printf("Error: Could not read%s %lx\n", (is_write ? " back" : ""), addr);
				ret = EXIT_FAILURE;
			} else {
				if (is_write) {
					// Write mode: read back check
					if (long_reg) {
						if (reg64 != write64) {
							printf("Error: Wrote 0x%lx, read back 0x%lx at 0x%lx\n", write64, reg64, addr);
							ret = EXIT_FAILURE;
						}
					} else {
						if (reg32 != write32) {
							printf("Error: Wrote %x, read back %x at %lx\n", write32, reg32, addr);
							ret = EXIT_FAILURE;
						}
					}
				} else {
					// Read mode: print out register contents
					if (long_reg)
						printf("0x%lx: 0x%lx\n", addr, reg64);
					else
						printf("0x%lx: 0x%x\n", addr, reg32);
				}
			}
		}
	}

exit:
	xgs_reg_close();
	return ret;
}
