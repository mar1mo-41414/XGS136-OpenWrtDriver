/*
 * mvmdio-stats - MIB (RMON) counter reader for the 88E6193X in the
 * Sophos XGS136, via /dev/mvmdio-uio (SMI multichip / clause-22
 * indirect access), without loading the MSD driver (loading it resets
 * the switch).
 *
 * Why this tool exists: the switch MIB counters are not plain
 * registers. Per MSD (dev/amethyst/src/api/Amethyst_msdPortRmon.c,
 * Amethyst_statsReadCounter_MultiChip), reading one counter is a
 * capture sequence against the Global 1 Stats Operation register
 * (internal device 0x1B, register 0x1D):
 *
 *   1. poll Stats Operation bit 15 (StatsBusy) until it reads 0
 *   2. write the Stats Operation register with
 *        (1<<15) | (STATS_READ_COUNTER=4 << 12) | ((port+1) << 5)
 *        | (bank1 ? 1<<10 : 0) | (counter & 0x1f)
 *   3. poll StatsBusy until 0 again
 *   4. read Stats Counter registers 0x1E (upper) / 0x1F (lower)
 *
 * Write discipline: the capture above is the ONLY reason this tool
 * ever writes a switch register, and the write surface is hard-limited
 * in mc_write() below:
 *
 *   - the indirect write target must be device 0x1B, register 0x1D
 *     (Global 1 Stats Operation) - nothing else can be written at all;
 *   - the value must be a READ_COUNTER command word (busy bit set,
 *     operation field == 4, bit 11 clear, port field (port+1)<<5 for
 *     port 0..10). FLUSH operations (1/2) and every other operation
 *     are refused in code before any bus traffic is generated.
 *
 * READ_COUNTER is a capture-and-read operation: it does not clear or
 * modify the counter itself (only the FLUSH operations do, and they
 * are unreachable here).
 *
 * Bus arbitration mirrors MSD: the named semaphore
 * "/mvmdio-uio-genRdWr" (MDIO_SEM_REG_RD_WR) is taken around each
 * single multichip transaction (as in mvmdio-reader / msdGetAnyReg),
 * and "/mvmdio-uio-stats" (MDIO_SEM_STATS_REGS, MSD's statsRegsSem)
 * is taken around each whole capture sequence, mirroring
 * Amethyst_statsOperationPerform. Neither semaphore is created or
 * unlinked by this tool.
 *
 * Transport references (vendor GPL sources, SFOS_OSS-22.0.1,
 * umsd.tar.bz2):
 *   - mvmdio_uio.c / libMRegAccess_mvmdio_uio/Wrapper.c : /dev/mvmdio-uio ABI
 *   - src/driver/msdHwAccess.c        : msdMultiAddrRead / msdMultiAddrWrite
 *   - dev/amethyst/src/api/Amethyst_msdPortRmon.c : stats capture sequence
 *   - dev/amethyst/include/api/Amethyst_msdPortRmon.h : counter enumeration
 *   - dev/amethyst/include/driver/Amethyst_msdDrvSwRegs.h :
 *       AMETHYST_GLOBAL1_DEV_ADDR = 0x1B, STATS_OPERATION = 0x1D,
 *       STATS_COUNTER3_2 = 0x1E, STATS_COUNTER1_0 = 0x1F
 *   - host/linux/libMRegAccess_mvmdio_uio/mdio_sem.h : semaphore names
 *
 * Build variants:
 *   normal        : talks to /dev/mvmdio-uio
 *   -DMVMDIO_MOCK : simulated switch behind the transport, for
 *                   host-side self tests (see selftest.sh). The mock
 *                   aborts the process (exit 99) if the tool ever
 *                   issues a write outside the single permitted
 *                   pattern (an indirect WRITE_22 whose target is the
 *                   Stats Operation register and whose value is a
 *                   READ_COUNTER command word).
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
#define SMI_OP_WRITE_22    (1u << 10)  /* MSD_SMI_WRITE_22 << MSD_SMI_OP_BIT   */
#define SMI_DEV_ADDR_BIT   5       /* MSD_SMI_DEV_ADDR_BIT */
#define SMI_CMD_READ_WORD(dev, reg) \
	((uint16_t)(SMI_BUSY | SMI_MODE_CLAUSE22 | SMI_OP_READ_22 | \
		    (((dev) & 0x1f) << SMI_DEV_ADDR_BIT) | ((reg) & 0x1f)))
#define SMI_CMD_WRITE_WORD(dev, reg) \
	((uint16_t)(SMI_BUSY | SMI_MODE_CLAUSE22 | SMI_OP_WRITE_22 | \
		    (((dev) & 0x1f) << SMI_DEV_ADDR_BIT) | ((reg) & 0x1f)))

#define BUSY_POLL_MAX      1000    /* MSD_SMI_ACCESS_LOOP */
#define CONSIST_MAX        8       /* attempts to get 2 consecutive equal reads */
#define SEM_WAIT_SEC       3
#define STATS_SEM_WAIT_SEC 10

#define REG_SWITCH_ID      0x03    /* AMETHYST_QD_REG_SWITCH_ID   */
#define NUM_PORTS          11      /* 88E6193X: ports 0..10 */

/* Global 1 statistics unit (Amethyst_msdDrvSwRegs.h) */
#define G1_DEV             0x1B    /* AMETHYST_GLOBAL1_DEV_ADDR */
#define REG_STATS_OP       0x1D    /* AMETHYST_QD_REG_STATS_OPERATION */
#define REG_STATS_CNT_HI   0x1E    /* AMETHYST_QD_REG_STATS_COUNTER3_2 */
#define REG_STATS_CNT_LO   0x1F    /* AMETHYST_QD_REG_STATS_COUNTER1_0 */
#define STATS_BUSY         0x8000  /* StatsBusy bit of the operation register */
#define STATS_OP_READ_COUNTER 4    /* Amethyst_STATS_READ_COUNTER */
#define STATS_BANK_BIT     (1u << 10) /* set when counter & AMETHYST_MSD_TYPE_BANK */
#define TYPE_BANK          0x400   /* AMETHYST_MSD_TYPE_BANK */

#define DEV_PATH_DEFAULT   "/dev/mvmdio-uio"
#define SEM_NAME_DEFAULT   "/mvmdio-uio-genRdWr"
#define STATS_SEM_DEFAULT  "/mvmdio-uio-stats"

enum {
	RC_OK = 0,
	RC_USAGE = 1,        /* bad args / cannot open device or semaphore */
	RC_TRANSACTION = 2,  /* io error or BUSY never cleared */
	RC_INCONSISTENT = 3, /* no two consecutive equal reads */
	RC_ID_MISMATCH = 4,  /* switch ID is not 0x193x */
	RC_SEM_TIMEOUT = 5   /* semaphore not acquired in time */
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
/* address plus the register files the stats tool touches: device 0    */
/* (switch ID) and device 0x1B (Stats Operation / Counter registers),  */
/* backed by a deterministic counter table. A command write starts a   */
/* transaction that stays BUSY for a few polls and then completes:     */
/* for READ_22 the addressed register is deposited into the data       */
/* register; for WRITE_22 the pending data-register value is stored    */
/* into the addressed register - and if that register is the Stats     */
/* Operation register, the capture is performed (the selected counter  */
/* is loaded into the counter registers and StatsBusy clears after a   */
/* couple of polls of the operation register).                         */
/*                                                                     */
/* Any write outside the permitted pattern aborts the process with     */
/* exit code 99:                                                         */
/*   - a write to anything but the SMI command / data registers        */
/*   - a command word that is neither READ_22 nor WRITE_22             */
/*   - a WRITE_22 whose target is not (0x1B, 0x1D)                     */
/*   - a WRITE_22 whose value is not a READ_COUNTER command word       */
/*                                                                     */
/* Environment knobs:                                                  */
/*   MVMDIO_MOCK_GARBLE=1  first completed read returns a wrong value  */
/*   MVMDIO_MOCK_STUCK=1   SMI BUSY never clears                       */
/* ------------------------------------------------------------------ */

static uint16_t mock_regs[32][32];
static uint32_t mock_cntrs[NUM_PORTS][64]; /* [port][bank*32 + idx] */
static uint16_t mock_data_reg;
static int mock_pending;
static int mock_busy_left;
static int mock_pend_dev, mock_pend_reg, mock_pend_write;
static uint16_t mock_pend_data;
static int mock_stats_busy_left;
static int mock_garble_armed, mock_stuck;

static void mock_violation(const char *what, int phy, int reg, uint16_t val)
{
	fprintf(stderr, "MOCK VIOLATION: %s (phy=%d reg=%d val=0x%04x)\n",
		what, phy, reg, val);
	_exit(99);
}

/* Validate a Stats Operation command word exactly as the tool's own
 * guard does; the mock is the second line of defence. */
static int mock_stats_cmd_ok(uint16_t v)
{
	int portfield;

	if ((v & STATS_BUSY) == 0)
		return 0;
	if (((v >> 12) & 0x7) != STATS_OP_READ_COUNTER)
		return 0;
	if (v & 0x0800)
		return 0;
	portfield = (v >> 5) & 0x1f;
	if (portfield < 1 || portfield > NUM_PORTS)
		return 0;
	return 1;
}

static void mock_complete(void)
{
	if (!mock_pend_write) {
		mock_data_reg = mock_regs[mock_pend_dev][mock_pend_reg];
		if (mock_garble_armed) {
			mock_garble_armed = 0;
			mock_data_reg ^= 0x5a5a;
		}
		return;
	}
	/* WRITE_22 completion */
	mock_regs[mock_pend_dev][mock_pend_reg] = mock_pend_data;
	if (mock_pend_dev == G1_DEV && mock_pend_reg == REG_STATS_OP) {
		uint16_t cmd = mock_pend_data;
		int port = ((cmd >> 5) & 0x1f) - 1;
		int bank = (cmd & STATS_BANK_BIT) ? 1 : 0;
		int idx = cmd & 0x1f;
		uint32_t v = mock_cntrs[port][bank * 32 + idx];

		mock_regs[G1_DEV][REG_STATS_CNT_HI] = (uint16_t)(v >> 16);
		mock_regs[G1_DEV][REG_STATS_CNT_LO] = (uint16_t)(v & 0xffff);
		/* StatsBusy reads back set for the next couple of polls
		 * of the operation register, then clears. */
		mock_regs[G1_DEV][REG_STATS_OP] =
			(uint16_t)(cmd & ~STATS_BUSY);
		mock_stats_busy_left = 2;
	}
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
		mock_pending = 0;
		mock_complete();
		*val = 0;
		return 0;
	}
	if (phy == g_addr && reg == SMI_DATA_REG) {
		*val = mock_data_reg;
		return 0;
	}
	*val = mock_regs[phy & 0x1f][reg & 0x1f];
	if (phy == G1_DEV && reg == REG_STATS_OP &&
	    mock_stats_busy_left > 0) {
		mock_stats_busy_left--;
		*val = (uint16_t)(*val | STATS_BUSY);
	}
	return 0;
}

static int raw_write(int bus, int phy, int reg, uint16_t val)
{
	int op;

	(void)bus;
	if (phy != g_addr)
		mock_violation("write outside SMI base address", phy, reg, val);
	if (reg == SMI_DATA_REG) {
		mock_pend_data = val;
		return 0;
	}
	if (reg != SMI_CMD_REG)
		mock_violation("write outside SMI command register", phy, reg, val);
	if (!(val & SMI_BUSY))
		mock_violation("command word without BUSY bit", phy, reg, val);
	if (!(val & SMI_MODE_CLAUSE22))
		mock_violation("command word without CLAUSE22 bit", phy, reg, val);
	op = (val >> 10) & 0x3;
	mock_pend_dev = (val >> SMI_DEV_ADDR_BIT) & 0x1f;
	mock_pend_reg = val & 0x1f;
	if (op == 2) { /* READ_22 */
		mock_pend_write = 0;
	} else if (op == 1) { /* WRITE_22 */
		if (mock_pend_dev != G1_DEV || mock_pend_reg != REG_STATS_OP)
			mock_violation("WRITE_22 target is not the Stats "
				       "Operation register", phy, reg, val);
		if (!mock_stats_cmd_ok(mock_pend_data))
			mock_violation("WRITE_22 value is not a READ_COUNTER "
				       "command word", phy, reg, val);
		mock_pend_write = 1;
	} else {
		mock_violation("command word is neither READ_22 nor WRITE_22",
			       phy, reg, val);
	}
	mock_pending = 1;
	mock_busy_left = 3;
	return 0;
}

static int transport_open(void)
{
	int p, b, i;

	mock_regs[0][REG_SWITCH_ID] = 0x1930;
	for (p = 0; p < NUM_PORTS; p++)
		for (b = 0; b < 2; b++)
			for (i = 0; i < 32; i++)
				mock_cntrs[p][b * 32 + i] =
					0x10000000u + ((uint32_t)p << 16) +
					((uint32_t)b << 12) + (uint32_t)i;
	mock_garble_armed = getenv("MVMDIO_MOCK_GARBLE") != NULL;
	mock_stuck = getenv("MVMDIO_MOCK_STUCK") != NULL;
	return 0;
}

#endif /* MVMDIO_MOCK */

/* ------------------------------------------------------------------ */
/* Named semaphores (same convention as MSD / BSP)                     */
/* ------------------------------------------------------------------ */

static sem_t *g_sem = SEM_FAILED;        /* genRdWr: per transaction */
static int g_sem_mode = 0; /* 0 = auto (use if present), 1 = required, 2 = off */
static sem_t *g_stats_sem = SEM_FAILED;  /* stats: per capture sequence */
static int g_stats_sem_mode = 0;

static int sem_setup_one(sem_t **sem, const char *name, int mode,
			 const char *label)
{
	if (mode == 2)
		return 0;
	/* No O_CREAT: never invent a semaphore the daemon does not use. */
	*sem = sem_open(name, 0);
	if (*sem == SEM_FAILED) {
		if (mode == 1) {
			fprintf(stderr, "error: %s semaphore %s not present: %s\n",
				label, name, strerror(errno));
			return -1;
		}
		fprintf(stderr,
			"warning: %s semaphore %s not present (%s); "
			"continuing without it\n",
			label, name, strerror(errno));
		return 0;
	}
	{
		int v = -1;

		if (sem_getvalue(*sem, &v) == 0)
			fprintf(stderr, "info: %s semaphore %s present, value=%d\n",
				label, name, v);
	}
	return 0;
}

static int sem_acquire_t(sem_t *sem, int wait_sec)
{
	struct timespec ts;

	if (sem == SEM_FAILED)
		return 0;
	if (clock_gettime(CLOCK_REALTIME, &ts) != 0)
		return -1;
	ts.tv_sec += wait_sec;
	while (sem_timedwait(sem, &ts) != 0) {
		if (errno == EINTR)
			continue;
		return -1; /* ETIMEDOUT or hard error */
	}
	return 1; /* held */
}

static void sem_release(sem_t *sem, int held)
{
	if (held == 1)
		sem_post(sem);
}

/* ------------------------------------------------------------------ */
/* Multichip indirect read (msdMultiAddrRead equivalent)               */
/* ------------------------------------------------------------------ */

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

	held = sem_acquire_t(g_sem, SEM_WAIT_SEC);
	if (held < 0)
		return RC_SEM_TIMEOUT;

	rc = wait_not_busy();
	if (rc != RC_OK)
		goto out;
	if (raw_write(g_bus, g_addr, SMI_CMD_REG,
		      SMI_CMD_READ_WORD(dev, reg)) != 0) {
		rc = RC_TRANSACTION;
		goto out;
	}
	rc = wait_not_busy();
	if (rc != RC_OK)
		goto out;
	if (raw_read(g_bus, g_addr, SMI_DATA_REG, val) != 0)
		rc = RC_TRANSACTION;
out:
	sem_release(g_sem, held);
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
/* Multichip indirect write (msdMultiAddrWrite equivalent) - the one   */
/* and only write path in this tool, hard-limited to the Stats         */
/* Operation register with a READ_COUNTER command word.                */
/* ------------------------------------------------------------------ */

static int stats_cmd_ok(int dev, int reg, uint16_t val)
{
	int portfield;

	if (dev != G1_DEV || reg != REG_STATS_OP)
		return 0;
	if ((val & STATS_BUSY) == 0)
		return 0;
	if (((val >> 12) & 0x7) != STATS_OP_READ_COUNTER)
		return 0;
	if (val & 0x0800) /* bit 11 is never set by MSD's construction */
		return 0;
	portfield = (val >> 5) & 0x1f; /* (port + 1) */
	if (portfield < 1 || portfield > NUM_PORTS)
		return 0;
	return 1;
}

static int mc_write_stats_op(uint16_t val)
{
	int held, rc;

	/* Refuse anything that is not a Stats Operation READ_COUNTER
	 * command before generating any bus traffic. */
	if (!stats_cmd_ok(G1_DEV, REG_STATS_OP, val)) {
		fprintf(stderr, "error: refusing indirect write: not a "
			"Stats Operation READ_COUNTER command "
			"(val=0x%04x)\n", val);
		return RC_USAGE;
	}

	held = sem_acquire_t(g_sem, SEM_WAIT_SEC);
	if (held < 0)
		return RC_SEM_TIMEOUT;

	rc = wait_not_busy();
	if (rc != RC_OK)
		goto out;
	if (raw_write(g_bus, g_addr, SMI_DATA_REG, val) != 0) {
		rc = RC_TRANSACTION;
		goto out;
	}
	if (raw_write(g_bus, g_addr, SMI_CMD_REG,
		      SMI_CMD_WRITE_WORD(G1_DEV, REG_STATS_OP)) != 0) {
		rc = RC_TRANSACTION;
		goto out;
	}
	rc = wait_not_busy();
out:
	sem_release(g_sem, held);
	return rc;
}

/* ------------------------------------------------------------------ */
/* Stats capture (Amethyst_statsReadCounter_MultiChip equivalent)      */
/* ------------------------------------------------------------------ */

/* Poll the Stats Operation register until StatsBusy reads 0 on two
 * consecutive reads (a single garbled read must not let us proceed
 * into a capture that is still running). */
static int wait_stats_ready(void)
{
	int i, clear = 0;

	for (i = 0; i < BUSY_POLL_MAX; i++) {
		uint16_t v;
		int rc = mc_read(G1_DEV, REG_STATS_OP, &v);

		if (rc != RC_OK)
			return rc;
		if ((v & STATS_BUSY) == 0) {
			if (++clear >= 2)
				return RC_OK;
		} else {
			clear = 0;
		}
	}
	return RC_TRANSACTION;
}

static int stats_capture_once(int port, int counter, uint32_t *out)
{
	uint16_t cmd = 0, hi = 0, lo = 0;
	int held, rc, attempts;

	cmd = (uint16_t)(STATS_BUSY |
			 (STATS_OP_READ_COUNTER << 12) |
			 ((port + 1) << 5) |
			 ((counter & TYPE_BANK) ? STATS_BANK_BIT : 0) |
			 (counter & 0x1f));

	held = sem_acquire_t(g_stats_sem, STATS_SEM_WAIT_SEC);
	if (held < 0)
		return RC_SEM_TIMEOUT;

	rc = wait_stats_ready();
	if (rc != RC_OK)
		goto out;
	rc = mc_write_stats_op(cmd);
	if (rc != RC_OK)
		goto out;
	rc = wait_stats_ready();
	if (rc != RC_OK)
		goto out;
	rc = mc_read_verified(G1_DEV, REG_STATS_CNT_HI, &hi, &attempts);
	if (rc != RC_OK)
		goto out;
	rc = mc_read_verified(G1_DEV, REG_STATS_CNT_LO, &lo, &attempts);
	if (rc != RC_OK)
		goto out;
	*out = ((uint32_t)hi << 16) | lo;
out:
	sem_release(g_stats_sem, held);
	return rc;
}

/* Capture with garble resistance: two captures; if they disagree, a
 * third is taken and the median wins. Counters are monotonic, so the
 * median of three is a sound representative even on a live port. */
static int stats_capture(int port, int counter, uint32_t *out)
{
	uint32_t a, b, c, tmp;
	int rc;

	rc = stats_capture_once(port, counter, &a);
	if (rc != RC_OK)
		return rc;
	rc = stats_capture_once(port, counter, &b);
	if (rc != RC_OK)
		return rc;
	if (a == b) {
		*out = a;
		return RC_OK;
	}
	rc = stats_capture_once(port, counter, &c);
	if (rc != RC_OK)
		return rc;
	/* median of a, b, c */
	if (a > b) { tmp = a; a = b; b = tmp; }
	if (b > c) { tmp = b; b = c; c = tmp; }
	if (a > b) { tmp = a; a = b; b = tmp; }
	*out = b;
	return RC_OK;
}

/* ------------------------------------------------------------------ */
/* Counter names (Amethyst_msdPortRmon.h)                              */
/* ------------------------------------------------------------------ */

static const char *const bank0_names[32] = {
	"InGoodOctetsLo", "InGoodOctetsHi", "InBadOctets", "OutFCSErr",
	"InUnicasts", "Deferred", "InBroadcasts", "InMulticasts",
	"Octets64", "Octets127", "Octets255", "Octets511",
	"Octets1023", "OctetsMax", "OutOctetsLo", "OutOctetsHi",
	"OutUnicasts", "Excessive", "OutMulticasts", "OutBroadcasts",
	"Single", "OutPause", "InPause", "Multiple",
	"InUndersize", "InFragments", "InOversize", "InJabber",
	"InRxErr", "InFCSErr", "Collisions", "Late"
};

static const char *const bank1_names[32] = {
	"InDiscards", "InFiltered", "InAccepted", "InBadAccepted",
	"InGoodAvbClassA", "InGoodAvbClassB", "InBadAvbClassA",
	"InBadAvbClassB", "TCAMCounter0", "TCAMCounter1", "TCAMCounter2",
	"TCAMCounter3", "InDroppedAvbA", "InDroppedAvbB", "InDaUnknown",
	"InMGMT", "OutQueue0", "OutQueue1", "OutQueue2", "OutQueue3",
	"OutQueue4", "OutQueue5", "OutQueue6", "OutQueue7",
	"OutCutThrough", "InBadQbv", "OutOctetsA", "OutOctetsB",
	"OutYel", "OutDroppedYel", "OutDiscards", "OutMGMT"
};

static const char *counter_name(int counter)
{
	if (counter & TYPE_BANK)
		return bank1_names[counter & 0x1f];
	return bank0_names[counter & 0x1f];
}

static int counter_valid(int counter)
{
	if (counter < 0)
		return 0;
	if (counter <= 0x1f)
		return 1;
	if (counter >= TYPE_BANK && counter <= TYPE_BANK + 0x1f)
		return 1;
	return 0;
}

/* The observation subset: frame/octet flow in both directions plus
 * the switch-side discard/filter counters. */
static const int subset[] = {
	0,        /* InGoodOctetsLo */
	4,        /* InUnicasts */
	6,        /* InBroadcasts */
	7,        /* InMulticasts */
	14,       /* OutOctetsLo */
	16,       /* OutUnicasts */
	18,       /* OutMulticasts */
	19,       /* OutBroadcasts */
	29,       /* InFCSErr */
	TYPE_BANK + 0,   /* InDiscards */
	TYPE_BANK + 1,   /* InFiltered */
	TYPE_BANK + 2,   /* InAccepted */
	TYPE_BANK + 30,  /* OutDiscards */
};
#define SUBSET_LEN (sizeof(subset) / sizeof(subset[0]))

/* ------------------------------------------------------------------ */
/* Commands                                                            */
/* ------------------------------------------------------------------ */

static int check_id(void)
{
	uint16_t v = 0;
	int attempts = 0, rc;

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

static int print_counter(int port, int counter)
{
	uint32_t v;
	int rc = stats_capture(port, counter, &v);

	if (rc != RC_OK) {
		fprintf(stderr, "error: port %d counter %s read failed "
			"(rc=%d)\n", port, counter_name(counter), rc);
		return rc;
	}
	printf("port %2d %-16s = %u\n", port, counter_name(counter), v);
	fflush(stdout);
	return RC_OK;
}

static int cmd_counter(const char *port_s, const char *counter_s)
{
	char *end;
	long port, counter;
	int rc;

	port = strtol(port_s, &end, 0);
	if (*end != '\0' || port < 0 || port >= NUM_PORTS) {
		fprintf(stderr, "error: bad port '%s' (0..%d)\n",
			port_s, NUM_PORTS - 1);
		return RC_USAGE;
	}
	counter = strtol(counter_s, &end, 0);
	if (*end != '\0' || !counter_valid((int)counter)) {
		fprintf(stderr, "error: bad counter '%s' "
			"(0..31 or 0x400..0x41f)\n", counter_s);
		return RC_USAGE;
	}
	rc = check_id();
	if (rc != RC_OK)
		return rc;
	return print_counter((int)port, (int)counter);
}

static int cmd_mib(const char *port_s)
{
	char *end;
	long port;
	size_t k;
	int rc;

	port = strtol(port_s, &end, 0);
	if (*end != '\0' || port < 0 || port >= NUM_PORTS) {
		fprintf(stderr, "error: bad port '%s' (0..%d)\n",
			port_s, NUM_PORTS - 1);
		return RC_USAGE;
	}
	rc = check_id();
	if (rc != RC_OK)
		return rc;
	for (k = 0; k < SUBSET_LEN; k++) {
		rc = print_counter((int)port, subset[k]);
		if (rc != RC_OK)
			return rc;
	}
	return RC_OK;
}

static int cmd_mib_all(void)
{
	int p, rc;
	size_t k;

	rc = check_id();
	if (rc != RC_OK)
		return rc;
	for (p = 0; p < NUM_PORTS; p++) {
		for (k = 0; k < SUBSET_LEN; k++) {
			rc = print_counter(p, subset[k]);
			if (rc != RC_OK)
				return rc;
		}
	}
	return RC_OK;
}

static void usage(const char *argv0)
{
	fprintf(stderr,
		"usage: %s [options] <counter PORT COUNTER|mib PORT|mib-all>\n"
		"  --bus N           mvmdio-uio bus id (default 0)\n"
		"  --addr A          switch SMI base address (default 2)\n"
		"  --dev PATH        device node (default %s)\n"
		"  --sem             use the genRdWr semaphore if present (default)\n"
		"  --sem-required    fail if the genRdWr semaphore is absent\n"
		"  --no-sem          never touch the genRdWr semaphore\n"
		"  --sem-name NAME   genRdWr semaphore name (default %s)\n"
		"  --stats-sem-name NAME  stats semaphore name (default %s)\n"
		"COUNTER is 0..31 (bank 0) or 0x400..0x41f (bank 1).\n"
		"The only switch-register write ever issued is the Stats\n"
		"Operation READ_COUNTER capture command (Global 1, reg 0x1D).\n",
		argv0, DEV_PATH_DEFAULT, SEM_NAME_DEFAULT, STATS_SEM_DEFAULT);
}

int main(int argc, char *argv[])
{
	const char *sem_name = SEM_NAME_DEFAULT;
	const char *stats_sem_name = STATS_SEM_DEFAULT;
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
		else if (strcmp(argv[i], "--stats-sem-name") == 0 && i + 1 < argc)
			stats_sem_name = argv[++i];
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
	if (sem_setup_one(&g_sem, sem_name, g_sem_mode, "genRdWr") != 0)
		return RC_USAGE;
	if (sem_setup_one(&g_stats_sem, stats_sem_name, g_stats_sem_mode,
			  "stats") != 0)
		return RC_USAGE;

	if (strcmp(argv[i], "counter") == 0 && i + 2 < argc)
		rc = cmd_counter(argv[i + 1], argv[i + 2]);
	else if (strcmp(argv[i], "mib") == 0 && i + 1 < argc)
		rc = cmd_mib(argv[i + 1]);
	else if (strcmp(argv[i], "mib-all") == 0)
		rc = cmd_mib_all();
	else {
		usage(argv[0]);
		rc = RC_USAGE;
	}

	if (g_sem != SEM_FAILED)
		sem_close(g_sem);
	if (g_stats_sem != SEM_FAILED)
		sem_close(g_stats_sem);
	return rc;
}
