#include "xgs_reg.h"
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>

int devmem = -1;

// Init memory-mapped file for accessing CSRs.
// Must be called by the application before using other functions
int xgs_reg_init()
{
	// open /dev/mem
	if (devmem < 0)
		devmem = open("/dev/mem", O_RDWR | O_SYNC);
	if (devmem < 0)
		return EXIT_FAILURE;

	return 0;
}

void xgs_reg_close()
{
	close(devmem);
}

/*
 * NOTE: based on code from Marvell txcsr utility
 * Maps register hardware address to virtual user space accessible address.
 *
 * Register address is mapped to user space from where register read/write
 * operation is performed.
 *
 * INPUT : Register h/w address
 * OUTPUT: Virtual,user space, address to access register.
 */
void *map_reg_pa_to_va(uint64_t reg_pa, void **mapping)
{
	uint64_t reg_offset;
	uint8_t *hw_addr;
	__off64_t  reg_base;
	size_t length;

	length = getpagesize();
	reg_offset = reg_pa % length;
	reg_base = reg_pa - reg_offset;

	hw_addr = mmap(NULL, length, PROT_READ | PROT_WRITE, MAP_SHARED, devmem, reg_base);
	if (hw_addr == MAP_FAILED)
		return MAP_FAILED;
	*mapping = hw_addr;

	return (hw_addr + reg_offset);
}

void unmap_va(void *mapping)
{
	munmap(mapping, getpagesize());
}

/*
 * tx_csr_read8_by_paddr
 * Reads an 8-byte CSR on the Octeon TX/TX2 NPU
 *
 * Params:
 * addr (uint64_t): physical address of the register
 * reg (uint64_t *): pointer to unsigned 64-bit int that stores register contents
 *
 * Outputs:
 * Return: -1 if memory map fails. 0 on read success
 * *reg is populated with the contents of the CSR
 */
int tx_csr_read8_by_paddr(uint64_t addr, uint64_t *reg)
{
	void *va;
	void *mapping;

	va = map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*reg = *((uint64_t *)va);
	unmap_va(mapping);

	return 0;
}

/*
 * tx_csr_read4_by_paddr
 * Reads an 4-byte CSR on the Octeon TX/TX2 NPU
 *
 * Params:
 * addr (uint64_t): physical address of the register
 * reg (uint32_t *): pointer to unsigned 32-bit int that stores register contents
 *
 * Outputs:
 * Return: -1 if memory map fails. 0 on read success
 * *reg is populated with the contents of the CSR
 */
int tx_csr_read4_by_paddr(uint64_t addr, uint32_t *reg)
{
	void *va;
	void *mapping;

	va = map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*reg = *((uint32_t *)va);
	unmap_va(mapping);

	return 0;
}

int tx_csr_read2_by_paddr(uint64_t addr, uint16_t *reg)
{
	volatile void *va;
	void *mapping;

	va = map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*reg = *((uint16_t *)va);
	unmap_va(mapping);

	return 0;
}

int tx_csr_write8_by_paddr(uint64_t addr, uint64_t val)
{
	volatile uint64_t *va;
	void *mapping;

	va = (volatile uint64_t *)map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*va = val;
	unmap_va(mapping);

	return 0;
}

int tx_csr_write4_by_paddr(uint64_t addr, uint32_t val)
{
	volatile uint32_t *va;
	void *mapping;

	va = (volatile uint32_t *)map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*va = val;
	unmap_va(mapping);

	return 0;
}

int tx_csr_write2_by_paddr(uint64_t addr, uint16_t val)
{
	volatile uint16_t *va;
	void *mapping;

	va = (volatile uint16_t *)map_reg_pa_to_va(addr, &mapping);
	if (va == MAP_FAILED)
		return -1;
	*va = val;
	unmap_va(mapping);

	return 0;
}
