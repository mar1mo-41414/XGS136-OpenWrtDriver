/*
 * mvmdio-reader - read-only register reader for Marvell switches reached
 * through /dev/mvmdio-uio (SMI multichip / clause-22 indirect access).
 *
 * Purpose: read the switch ID and the per-port Port Based VLAN Map of the
 * 88E6193X in the Sophos XGS136 without loading the MSD driver (loading it
 * resets the switch). This tool performs exactly the indirect *read* transaction
 * that MSD's msdMultiAddrRead() performs, and nothing else:
 *
 *   - The only write ever issued is the SMI Command register write that
 *     starts a READ_22 indirect transaction (same as every register read
 *     the vendor daemon itself performs). The data register is never
 *     written, and the WRITE op code is never used. smi_command_write()
 *     below is the single call site of the raw write primitive and it
 *     hard-fails on anything that is not a command-register READ_22 word.
 *   - No MSD driver load, no switch reset, no state on the target: all
 *     results go to stdout, diagnostics to stderr.
 *
 * Bus arbitration: MSD wraps every multichip register access in the POSIX
 * named semaphore "/mvmdio-uio-genRdWr" (MDIO_SEM_REG_RD_WR; created by
 * the first MSD/BSP client, never unlinked). When that semaphore exists,
 * this reader takes it (timed wait) around each single multichip read,
 * mirroring msdGetAnyReg(). See docs/MVMDIO-READER.md for the full
 * concurrency evaluation.
 *
 * Transport references (vendor GPL sources, SFOS_OSS-22.0.1):
 *   - mvmdio_uio.c           : /dev/mvmdio-uio ABI (struct mii_data)
 *   - libMRegAccess_mvmdio_uio/Wrapper.c : userspace side of the ABI,
 *                              semaphore convention
 *   - src/driver/msdHwAccess.c           : msdMultiAddrRead() sequence
 *   - include/driver/msdHwAccess.h       : SMI command word constants
 *   - dev/amethyst .../Amethyst_msdPortCtrl.c : Port VLAN Map = port
 *                              device (baseRegAddr + port), register 0x06,
 *                              bits 0..10
 *
 * Build variants:
 *   normal        : talks to /dev/mvmdio-uio
 *   -DMVMDIO_MOCK : simulated switch behind the transport, for host-side
 *                   self tests (see selftest.sh). The mock aborts the
 *                   process if the reader ever writes anything but a
 *                   READ_22 command word to the command register.
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <semaphore.h>

/* ------------------------------------------------------------------ */
/* Constants (include/driver/msdHwAccess.h)                            */
/* ------------------------------------------------------------------ */

#define SMI_CMD_REG        0x0     /* MSD_REG_SMI_COMMAND */
#define SMI_DATA_REG       0x1     /* MSD_REG_SMI_DATA    */
#define SMI_BUSY           0x8000  /* MSD_SMI_BUSY        */
#define SMI_MODE_CLAUSE22  (1u << 12)  /* MSD_SMI_CLAUSE22 << MSD_SMI_MODE_BIT */
#define SMI_OP_READ_22     (2u << 10)  /* MSD_SMI_READ_22  << MSD_SMI_OP_BIT   */
#define SMI_DEV_ADDR_BIT   5       /* MSD_SMI_DEV_ADDR_BIT */
#define SMI_CMD_READ_WORD(dev, reg) \
	((uint16_t)(SMI_BUSY | SMI_MODE_CLAUSE22 | SMI_OP_READ_22 | \
		    (((dev) & 0x1f) << SMI_DEV_ADDR_BIT) | ((reg) & 0x1f)))

#define BUSY_POLL_MAX      1000    /* MSD_SMI_ACCESS_LOOP */
#define CONSIST_MAX        8       /* attempts to get 2 consecutive equal reads */
#define SEM_WAIT_SEC       3

#define REG_SWITCH_ID      0x03    /* AMETHYST_QD_REG_SWITCH_ID   */
#define REG_PORT_VLAN_MAP  0x06    /* AMETHYST_QD_REG_PORT_VLAN_MAP */
#define NUM_PORTS          11      /* 88E6193X: ports 0..10 */
#define VLAN_MAP_MASK      0x7ff   /* bits 0..10 */

#define DEV_PATH_DEFAULT   "/dev/mvmdio-uio"
#define SEM_NAME_DEFAULT   "/mvmdio-uio-genRdWr"

enum {
	RC_OK = 0,
	RC_USAGE = 1,        /* bad args / cannot open device or semaphore */
	RC_TRANSACTION = 2,  /* io error or BUSY never cleared */
	RC_INCONSISTENT = 3, /* no two consecutive equal reads */
	RC_ID_MISMATCH = 4,  /* switch ID is not 0x193x */
	RC_SEM_TIMEOUT = 5   /* semaphore not acquired within SEM_WAIT_SEC */
};

/* mvmdio-uio ABI: identical layout in mvmdio_uio.c, the vendor sample
 * and libMRegAccess_mvmdio_uio/Wrapper.c. */
typedef struct {
	int busId;
	int phyId;
	int reg;
	unsigned short data;
} mii_data;

static int g_bus = 0;
static int g_addr = 2;
static const char *g_dev_path = DEV_PATH_DEFAULT;

/* ------------------------------------------------------------------ */
/* Raw transport (real device)                                         */
/* ------------------------------------------------------------------ */

#ifndef MVMDIO_MOCK

static int g_fd = -1;

static int raw_read(int bus, int phy, int reg, uint16_t *val)
{
	mii_data mii;

	memset(&mii, 0, sizeof(mii));
	mii.busId = bus;
	mii.phyId = phy;
	mii.reg = reg;
	if (read(g_fd, (char *)&mii, sizeof(mii)) < 0)
		return -1;
	*val = mii.data;
	return 0;
}

static int raw_write(int bus, int phy, int reg, uint16_t val)
{
	mii_data mii;

	memset(&mii, 0, sizeof(mii));
	mii.busId = bus;
	mii.phyId = phy;
	mii.reg = reg;
	mii.data = val;
	if (write(g_fd, (char *)&mii, sizeof(mii)) < 0)
		return -1;
	return 0;
}

static int transport_open(void)
{
	g_fd = open(g_dev_path, O_RDWR);
	if (g_fd < 0) {
		fprintf(stderr, "error: cannot open %s: %s\n",
			g_dev_path, strerror(errno));
		return -1;
	}
	return 0;
}

#else /* MVMDIO_MOCK */
/* ------------------------------------------------------------------ */
/* Raw transport (simulated switch, host-side tests only)              */
/*                                                                     */
/* Simulates the SMI command/data register pair at the switch base     */
/* address plus a flat internal register file. A command write starts  */
/* a transaction that stays BUSY for a few polls and then deposits     */
/* the addressed register into the data register. Any write that is    */
/* not a READ_22 command word to the command register aborts the       */
/* process with exit code 99, so the self test proves the reader's     */
/* read-only discipline.                                               */
/*                                                                     */
/* Environment knobs:                                                  */
/*   MVMDIO_MOCK_GARBLE=1  first completed read returns a wrong value  */
/*   MVMDIO_MOCK_STUCK=1   BUSY never clears                           */
/* ------------------------------------------------------------------ */

static uint16_t mock_regs[32][32];
static uint16_t mock_data_reg;
static int mock_pending;
static int mock_busy_left;
static int mock_pend_dev, mock_pend_reg;
static int mock_garble_armed, mock_stuck;

static void mock_violation(const char *what, int phy, int reg, uint16_t val)
{
	fprintf(stderr, "MOCK VIOLATION: %s (phy=%d reg=%d val=0x%04x)\n",
		what, phy, reg, val);
	_exit(99);
}

static int raw_read(int bus, int phy, int reg, uint16_t *val)
{
	(void)bus;
	if (phy == g_addr && reg == SMI_CMD_REG) {
		if (!mock_pending) {
			*val = 0;
			return 0;
		}
		if (mock_stuck) {
			*val = SMI_BUSY;
			return 0;
		}
		if (--mock_busy_left > 0) {
			*val = SMI_BUSY;
			return 0;
		}
		/* transaction completes */
		mock_pending = 0;
		mock_data_reg = mock_regs[mock_pend_dev][mock_pend_reg];
		if (mock_garble_armed) {
			mock_garble_armed = 0;
			mock_data_reg ^= 0x5a5a;
		}
		*val = 0;
		return 0;
	}
	if (phy == g_addr && reg == SMI_DATA_REG) {
		*val = mock_data_reg;
		return 0;
	}
	*val = mock_regs[phy & 0x1f][reg & 0x1f];
	return 0;
}

static int raw_write(int bus, int phy, int reg, uint16_t val)
{
	(void)bus;
	if (phy != g_addr || reg != SMI_CMD_REG)
		mock_violation("write outside SMI command register", phy, reg, val);
	if (((val >> 10) & 0x3) != 0x2)
		mock_violation("command word is not READ_22", phy, reg, val);
	if (!(val & SMI_BUSY))
		mock_violation("command word without BUSY bit", phy, reg, val);
	mock_pend_dev = (val >> SMI_DEV_ADDR_BIT) & 0x1f;
	mock_pend_reg = val & 0x1f;
	mock_pending = 1;
	mock_busy_left = 3;
	return 0;
}

static int transport_open(void)
{
	int p;

	mock_regs[0][REG_SWITCH_ID] = 0x1930;
	/* vendor reference shape: port 0 = all ports, panels = port 0 only */
	mock_regs[0][REG_PORT_VLAN_MAP] = VLAN_MAP_MASK;
	for (p = 1; p < NUM_PORTS; p++)
		mock_regs[p][REG_PORT_VLAN_MAP] = 0x001;
	mock_garble_armed = getenv("MVMDIO_MOCK_GARBLE") != NULL;
	mock_stuck = getenv("MVMDIO_MOCK_STUCK") != NULL;
	return 0;
}

#endif /* MVMDIO_MOCK */

/* ------------------------------------------------------------------ */
/* Named semaphore (same convention as MSD / BSP)                      */
/* ------------------------------------------------------------------ */

static sem_t *g_sem = SEM_FAILED;
static int g_sem_mode = 0; /* 0 = auto (use if present), 1 = required, 2 = off */

static int sem_setup(const char *name)
{
	if (g_sem_mode == 2)
		return 0;
	/* No O_CREAT: never invent a semaphore the daemon does not use.
	 * MSD creates it at driver load, so on a target where UMSD_NPU has
	 * run it already exists. */
	g_sem = sem_open(name, 0);
	if (g_sem == SEM_FAILED) {
		if (g_sem_mode == 1) {
			fprintf(stderr, "error: semaphore %s not present: %s\n",
				name, strerror(errno));
			return -1;
		}
		fprintf(stderr,
			"warning: semaphore %s not present (%s); "
			"continuing without bus arbitration\n",
			name, strerror(errno));
		return 0;
	}
	{
		int v = -1;

		if (sem_getvalue(g_sem, &v) == 0)
			fprintf(stderr, "info: semaphore %s present, value=%d\n",
				name, v);
	}
	return 0;
}

static int sem_acquire(void)
{
	struct timespec ts;

	if (g_sem == SEM_FAILED)
		return 0;
	if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
		return -1;
	ts.tv_sec += SEM_WAIT_SEC;
	while (sem_timedwait(g_sem, &ts) != 0) {
		if (errno == EINTR)
			continue;
		return -1; /* ETIMEDOUT or hard error */
	}
	return 1; /* held */
}

static void sem_release(int held)
{
	if (held == 1)
		sem_post(g_sem);
}

/* ------------------------------------------------------------------ */
/* Multichip indirect read (msdMultiAddrRead equivalent)               */
/* ------------------------------------------------------------------ */

/* The single write primitive call site in this program. Only ever
 * writes a READ_22 command word to the SMI command register. */
static int smi_command_write(uint16_t word)
{
	if ((word & SMI_BUSY) == 0 ||
	    (word & SMI_MODE_CLAUSE22) == 0 ||
	    (word & SMI_OP_READ_22) == 0)
		return -1;
	return raw_write(g_bus, g_addr, SMI_CMD_REG, word);
}

static int wait_not_busy(void)
{
	int i;
	uint16_t cmd;

	for (i = 0; i < BUSY_POLL_MAX; i++) {
		if (raw_read(g_bus, g_addr, SMI_CMD_REG, &cmd) != 0)
			return RC_TRANSACTION;
		if ((cmd & SMI_BUSY) == 0)
			return RC_OK;
	}
	return RC_TRANSACTION;
}

/* One indirect read of internal device `dev`, register `reg`. */
static int mc_read(int dev, int reg, uint16_t *val)
{
	int held, rc;

	held = sem_acquire();
	if (held < 0)
		return RC_SEM_TIMEOUT;

	rc = wait_not_busy();
	if (rc != RC_OK)
		goto out;
	if (smi_command_write(SMI_CMD_READ_WORD(dev, reg)) != 0) {
		rc = RC_TRANSACTION;
		goto out;
	}
	rc = wait_not_busy();
	if (rc != RC_OK)
		goto out;
	if (raw_read(g_bus, g_addr, SMI_DATA_REG, val) != 0)
		rc = RC_TRANSACTION;
out:
	sem_release(held);
	return rc;
}

/* Repeat until two consecutive reads agree (the bus is shared with the
 * target's own agents; a foreign transaction can replace the data
 * register content mid-sequence). */
static int mc_read_verified(int dev, int reg, uint16_t *val, int *attempts)
{
	uint16_t prev = 0;
	int have_prev = 0, a, rc;

	for (a = 1; a <= CONSIST_MAX; a++) {
		uint16_t v;

		rc = mc_read(dev, reg, &v);
		if (rc != RC_OK)
			return rc;
		if (have_prev && v == prev) {
			*val = v;
			*attempts = a;
			return RC_OK;
		}
		prev = v;
		have_prev = 1;
	}
	return RC_INCONSISTENT;
}

/* ------------------------------------------------------------------ */
/* Commands                                                            */
/* ------------------------------------------------------------------ */

static int check_id(void)
{
	uint16_t v;
	int attempts, rc;

	rc = mc_read_verified(0, REG_SWITCH_ID, &v, &attempts);
	if (rc != RC_OK)
		return rc;
	printf("switch-id: dev 0 reg 0x%02x = 0x%04x "
	       "(device 0x%03x, revision %u, attempts %d)\n",
	       REG_SWITCH_ID, v, v >> 4, v & 0xf, attempts);
	if ((v >> 4) != 0x193) {
		fprintf(stderr, "error: unexpected switch id 0x%04x "
			"(expected 0x193x for 88E6193X); wrong bus/addr?\n", v);
		return RC_ID_MISMATCH;
	}
	return RC_OK;
}

static int cmd_id(void)
{
	return check_id();
}

static int cmd_vlanmap(void)
{
	int p, rc;

	/* Interlock: only sweep the map if the ID register confirms we
	 * are talking to the expected switch at the expected address. */
	rc = check_id();
	if (rc != RC_OK)
		return rc;
	for (p = 0; p < NUM_PORTS; p++) {
		uint16_t v;
		int attempts, i, first = 1;

		rc = mc_read_verified(p, REG_PORT_VLAN_MAP, &v, &attempts);
		if (rc != RC_OK) {
			fprintf(stderr, "error: port %d vlan-map read failed "
				"(rc=%d)\n", p, rc);
			return rc;
		}
		printf("port %2d: vlan-map = 0x%04x members:", p, v);
		for (i = 0; i < NUM_PORTS; i++) {
			if (v & (1u << i)) {
				printf("%s%d", first ? " " : ",", i);
				first = 0;
			}
		}
		if (first)
			printf(" (none)");
		printf(" (attempts %d)\n", attempts);
	}
	return RC_OK;
}

static int cmd_reg(const char *dev_s, const char *reg_s)
{
	char *end;
	long dev, reg;
	uint16_t v;
	int attempts, rc;

	dev = strtol(dev_s, &end, 0);
	if (*end != '\0' || dev < 0 || dev > 31) {
		fprintf(stderr, "error: bad device '%s' (0..31)\n", dev_s);
		return RC_USAGE;
	}
	reg = strtol(reg_s, &end, 0);
	if (*end != '\0' || reg < 0 || reg > 31) {
		fprintf(stderr, "error: bad register '%s' (0..31)\n", reg_s);
		return RC_USAGE;
	}
	rc = mc_read_verified((int)dev, (int)reg, &v, &attempts);
	if (rc != RC_OK)
		return rc;
	printf("reg: dev %ld reg 0x%02lx = 0x%04x (attempts %d)\n",
	       dev, reg, v, attempts);
	return RC_OK;
}

static void usage(const char *argv0)
{
	fprintf(stderr,
		"usage: %s [options] <id|vlanmap|reg DEV REG>\n"
		"  --bus N          mvmdio-uio bus id (default 0)\n"
		"  --addr A         switch SMI base address (default 2)\n"
		"  --dev PATH       device node (default %s)\n"
		"  --sem            use the mvmdio semaphore if present (default)\n"
		"  --sem-required   fail if the semaphore is absent\n"
		"  --no-sem         never touch the semaphore\n"
		"  --sem-name NAME  semaphore name (default %s)\n"
		"Read-only: the only write issued is the SMI command-register\n"
		"write that starts a clause-22 indirect read.\n",
		argv0, DEV_PATH_DEFAULT, SEM_NAME_DEFAULT);
}

int main(int argc, char *argv[])
{
	const char *sem_name = SEM_NAME_DEFAULT;
	int i = 1, rc;

	while (i < argc && argv[i][0] == '-') {
		if (strcmp(argv[i], "--bus") == 0 && i + 1 < argc)
			g_bus = atoi(argv[++i]);
		else if (strcmp(argv[i], "--addr") == 0 && i + 1 < argc)
			g_addr = atoi(argv[++i]);
		else if (strcmp(argv[i], "--dev") == 0 && i + 1 < argc)
			g_dev_path = argv[++i];
		else if (strcmp(argv[i], "--sem") == 0)
			g_sem_mode = 0;
		else if (strcmp(argv[i], "--sem-required") == 0)
			g_sem_mode = 1;
		else if (strcmp(argv[i], "--no-sem") == 0)
			g_sem_mode = 2;
		else if (strcmp(argv[i], "--sem-name") == 0 && i + 1 < argc)
			sem_name = argv[++i];
		else {
			usage(argv[0]);
			return RC_USAGE;
		}
		i++;
	}
	if (i >= argc) {
		usage(argv[0]);
		return RC_USAGE;
	}
	if (g_bus < 0 || g_bus > 7 || g_addr < 0 || g_addr > 31) {
		fprintf(stderr, "error: bus must be 0..7, addr 0..31\n");
		return RC_USAGE;
	}

	fprintf(stderr, "info: bus=%d addr=%d dev=%s\n",
		g_bus, g_addr, g_dev_path);
	if (transport_open() != 0)
		return RC_USAGE;
	if (sem_setup(sem_name) != 0)
		return RC_USAGE;

	if (strcmp(argv[i], "id") == 0)
		rc = cmd_id();
	else if (strcmp(argv[i], "vlanmap") == 0)
		rc = cmd_vlanmap();
	else if (strcmp(argv[i], "reg") == 0 && i + 2 < argc)
		rc = cmd_reg(argv[i + 1], argv[i + 2]);
	else {
		usage(argv[0]);
		rc = RC_USAGE;
	}

	if (g_sem != SEM_FAILED)
		sem_close(g_sem);
	return rc;
}
