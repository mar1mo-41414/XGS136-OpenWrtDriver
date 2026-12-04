/*
 * Copyright 2019 Sophos
 *
 * @file          xgs_f2w.c
 * @brief         Interface for Fail-to-Wire
 *
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <semaphore.h>
#include <errno.h>

#include <xgs_ftw.h>
#include <xgs_platform.h>
#include <xgs_cpld.h>

#include "xgs_platform_internal.h"

#define FTW_RESOURCE "/ftw"

struct xgs_ftw_handle {
	sem_t *sem_ftw;
	struct xgs_cpld_handle *xch;
	struct xgs_plt_handle *xph;
};

/* The two watchdog registers (to be replaced by header file) */
#define FTW_RELAY_WATCHDOG_REG_ENABLE        31    // 0=disable; 1=enable
#define FTW_RELAY_WATCHDOG_REG_RESET_COUNTER 30    // 0=deassert reset; 1=assert reset
#define FTW_RELAY_WATCHDOG_REG_STATUS        29    // 0=counter expired; 1=still counting
#define FTW_CLEAR_FAILURE_TYPE_REG           28    // 0=do nothing; 1=clear FTW_FAILURE_TYPE_REG
#define FTW_RELAY_WATCHDOG_REG_COUNTER_VALUE  0    // 6 bits; WD counter in .5 sec increments (0x01 - 0x3f)

/* The failure reason (if FTW bypass logic is automatically triggered) */
#define FTW_FAILURE_TYPE_REG_FTW_SYS_OK_ZERO 31 // if 1, FTW_SYS_OK output is currently set to 0
#define FTW_FAILURE_TYPE_REG_VDD_CORE_PGOOD  12 // ==0 detected
#define FTW_FAILURE_TYPE_REG_VDDQ_VTT_PGOOD  11 // ==0 detected
#define FTW_FAILURE_TYPE_REG_VDD_5V0_PGOOD   10 // == 0 detected
#define FTW_FAILURE_TYPE_REG_HOLDUP_3V3_PGOOD 9 // == 0 detected
#define FTW_FAILURE_TYPE_REG_VDDA_1V8_PGOOD   8 // == 0 detected
#define FTW_FAILURE_TYPE_REG_VDDA_0V9_PGOOD   7 // == 0 detected
#define FTW_FAILURE_TYPE_REG_PHY_VDD_PGOOD    6
#define FTW_FAILURE_TYPE_REG_SFP_3V3_PGOOD    5 // == 0 detected
#define FTW_FAILURE_TYPE_REG_VDD_3V3_PGOOD    4 // == 0 detected
#define FTW_FAILURE_TYPE_REG_ATX_12V0_PGOOD   3 // == 0 detected
#define FTW_FAILURE_TYPE_REG_ATX_5V0_PGOOD    2 // == 0 detected
#define FTW_FAILURE_TYPE_REG_ATX_PGOOD        1 // == 0 detected
#define FTW_FAILURE_TYPE_REG_EXPIRED          0 // Watchdog timer expired

/* Get address of the FTW watchdog register (FTW_RELAY_WATCHDOG_REG) */
int get_watchdog_reg(struct xgs_plt_handle *xph, uint32_t *addr)
{
	const char *s;

	s = xgs_plt_me_get(xph, "ftw.wdt"); /* watchdog timer */
	if (!s)
		return XGS_ERRNO(ENOENT);
	if (sscanf(s, "cpld:0x%x", addr) != 1)
		return XGS_ERRNO(EINVAL);
	return 0;
}

/* Get address of the FTW failure type register (FTW_FAILURE_TYPE_REG) */
int get_failure_type_reg(struct xgs_plt_handle *xph, uint32_t *addr)
{
	const char *s;

	s = xgs_plt_me_get(xph, "ftw.trigger");
	if (!s)
		return XGS_ERRNO(ENOENT);
	if (sscanf(s, "cpld:0x%x", addr) != 1)
		return XGS_ERRNO(EINVAL);
	return 0;
}

uint32_t getbit(uint32_t val, int bit)
{
	if (bit < 0 || bit > 31)
		return 0;
	return (val >> bit) & 0x1;
}

struct xgs_ftw_handle *xgs_ftw_open(void)
{
	struct xgs_ftw_handle *xfh = NULL;
	int serrno;

	xfh = calloc(1, sizeof(struct xgs_ftw_handle));
	if (!xfh)
		goto error_exit;
	xfh->xph = xgs_plt_open(O_RDONLY);
	if (!xfh->xph)
		goto error_exit;
	xfh->xch = xgs_cpld_open();
	if (!xfh->xch)
		goto error_exit;
	xfh->sem_ftw = sem_open(FTW_RESOURCE, O_CREAT | O_RDWR, S_IRWXU | S_IRWXG | S_IRWXO, 1);
	if (xfh->sem_ftw == SEM_FAILED)
		goto error_exit;
	goto exit;
error_exit:
	serrno = errno;
	if (xfh) {
		if (xfh->xph)
			xgs_plt_close(xfh->xph);
		if (xfh->xch)
			xgs_cpld_close(xfh->xch);
		if (xfh->sem_ftw && xfh->sem_ftw != SEM_FAILED)
			sem_close(xfh->sem_ftw);
		free(xfh);
		xfh = NULL;
		errno = serrno;
	}
exit:
	return xfh;
}

void xgs_ftw_close(struct xgs_ftw_handle *xfh)
{
	if (xfh) {
		if (xfh->xph)
			xgs_plt_close(xfh->xph);
		if (xfh->xch)
			xgs_cpld_close(xfh->xch);
		if (xfh->sem_ftw && xfh->sem_ftw != SEM_FAILED)
			sem_close(xfh->sem_ftw);
		free(xfh);
	}
}

/* Enable watchdog timer */
int xgs_ftw_arm_watchdog_timer(struct xgs_ftw_handle *xfh, int timeout)
{
	int rc;
	uint32_t val;
	uint32_t addr;

	if (!xfh)
		return XGS_ERRNO(EINVAL);
	if (timeout <= 0 || timeout > 31)
		return XGS_ERRNO(EINVAL);

	if (get_watchdog_reg(xfh->xph, &addr))
		return -1;

	rc = sem_wait(xfh->sem_ftw);
	if (rc < 0)
		return rc;

	/* Note - if watchdog counter expires (times out), the enable
	 * bit (bit 31) must be cleared and then reset to 1.
	 * Clear the enable bit (bit 31); set timer to 31 secs (0x3e).
	 */
	val = 0x0000003e;
	if (xgs_cpld_write(xfh->xch, 0, addr, val))
		goto err;

	/* Set timer, enable watchdog timer (bit 31), clear FAILURE_TYPE_REG (bit 28) */
	val = timeout * 2; /* half seconds */
	val |= BIT(FTW_RELAY_WATCHDOG_REG_ENABLE) | BIT(FTW_CLEAR_FAILURE_TYPE_REG);

	if (xgs_cpld_write(xfh->xch, 0, addr, val))
		goto err;

	sem_post(xfh->sem_ftw);
	return 0;
 err:
	sem_post(xfh->sem_ftw);
	return -1;
}

/* Disable watchdog timer */
int xgs_ftw_disable_watchdog_timer(struct xgs_ftw_handle *xfh)
{
	int rc;
	uint32_t addr;
	uint32_t val;

	if (!xfh)
		return XGS_ERRNO(EINVAL);

	if (get_watchdog_reg(xfh->xph, &addr))
		return -1;

	rc = sem_wait(xfh->sem_ftw);
	if (rc < 0)
		return rc;

	/* Clears the enable bit (bit 31), sets timer to 31 secs,
	 * clear FAILURE_TYPE_REG (bit 28)
	 */
	val = 0x0000003e;
	val |= BIT(FTW_CLEAR_FAILURE_TYPE_REG);
	if (xgs_cpld_write(xfh->xch, 0, addr, val))
		goto err;

	sem_post(xfh->sem_ftw);
	return 0;
 err:
	sem_post(xfh->sem_ftw);
	return -1;
}

/* Reset watchdog timer preventing timeout */
int xgs_ftw_tickle_watchdog_timer(struct xgs_ftw_handle *xfh)
{
	int rc;
	uint32_t val;
	uint32_t addr;

	if (!xfh)
		return XGS_ERRNO(EINVAL);

	if (get_watchdog_reg(xfh->xph, &addr))
		return -1;

	rc = sem_wait(xfh->sem_ftw);
	if (rc < 0)
		return rc;

	if (xgs_cpld_read(xfh->xch, 0, addr, &val))
		goto err;
	val |= BIT(FTW_RELAY_WATCHDOG_REG_RESET_COUNTER);    // assert reset
	if (xgs_cpld_write(xfh->xch, 0, addr, val))
		goto err;

	sem_post(xfh->sem_ftw);
	return 0;
 err:
	sem_post(xfh->sem_ftw);
	return -1;
}

/* Get status of watchdog timer */
int xgs_ftw_watchdog_timer_status(struct xgs_ftw_handle *xfh,
				  enum xgs_ftw_watchdog_timer_status *status,
				  uint32_t *ftw_trigger)
{
	uint32_t val;
	uint32_t addr;

	if (!xfh || !status)
		return XGS_ERRNO(EINVAL);

	/* Read hwinfo for watchdog register */
	if (get_watchdog_reg(xfh->xph, &addr))
		return -1;

	if (xgs_cpld_read(xfh->xch, 0, addr, &val))
		return -1;

	if (getbit(val, FTW_RELAY_WATCHDOG_REG_ENABLE) == 0)
		*status = xgs_ftw_watchdog_timer_status_disabled; /* Disabled */
	else if (getbit(val, FTW_RELAY_WATCHDOG_REG_STATUS) == 1)
		*status = xgs_ftw_watchdog_timer_status_armed;    /* Armed and still counting */
	else
		*status = xgs_ftw_watchdog_timer_status_timedout;  /* Timed out */

	/* Get FTW trigger */
	if (ftw_trigger) {
		if (get_failure_type_reg(xfh->xph, &addr))
			return -1;
		if (xgs_cpld_read(xfh->xch, 0, addr, ftw_trigger))
			return -1;
	}
	return 0;
}

static int get_ftw_bump_partner(struct xgs_plt_handle *xph, int p, int *partner_phy)
{
	int rc;
	int bump;
	char key[128];
	const char *pref;

	*partner_phy = -1;
	pref = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.ftwbump", pref, p);
	rc = xgs_plt_get_int(xph, key, &bump);
	if (rc < 0)
		goto exit;
	*partner_phy = p + bump;
	rc = 0;
exit:
	return rc;
}

static int get_ftwvalues(struct xgs_plt_handle *xph, int p, const char *type, int *cpld_name, int *reg, uint32_t *mask)
{
	int rc;
	int bump;
	char key[128];
	const char *ftwarm;
	long long tmask;
	char icpld_name;

	*cpld_name = 0;
	icpld_name = 0;

	snprintf(key, sizeof(key), "phy%d.ftw%s", p, type);
	ftwarm = xgs_plt_me_get(xph, key);
	if (!ftwarm) {
		rc = get_ftw_bump_partner(xph, p, &bump);
		if (rc < 0)
			goto exit;
		snprintf(key, sizeof(key), "phy%d.ftw%s", bump, type);
		ftwarm = xgs_plt_me_get(xph, key);
		if (!ftwarm) {
			rc = -1;
			goto exit;
		}
	}
	rc = sscanf(ftwarm, "cpld:%i:%lli", reg, &tmask);
	if (rc != 2) {
		rc = sscanf(ftwarm, "cpld%c:%i:%lli", &icpld_name, reg, &tmask);
		if (rc != 3) {
			rc = -1;
			goto exit;
		}
	}
	*cpld_name = icpld_name;
	*mask = tmask & 0xffffffff;
	rc = 0;
exit:
	return rc;
}

static int get_ftwarm(struct xgs_plt_handle *xph, int p, int *cpld_name, int *reg, uint32_t *mask)
{
	return get_ftwvalues(xph, p, "arm", cpld_name, reg, mask);
}

static int get_ftwcmd(struct xgs_plt_handle *xph, int p, int *cpld_name, int *reg, uint32_t *mask)
{
	return get_ftwvalues(xph, p, "cmd", cpld_name, reg, mask);
}

static int get_ftwstatus(struct xgs_plt_handle *xph, int p, int *cpld_name, int *reg, uint32_t *mask)
{
	return get_ftwvalues(xph, p, "status", cpld_name, reg, mask);
}

/* Arm FTW port */
int xgs_ftw_arm(struct xgs_ftw_handle *xfh, const char *label, enum xgs_ftw_arm_action action)
{
	int rc;
	int p;
	int cpld_name;
	int reg;
	uint32_t mask;
	uint32_t val;

	if (!xfh)
		return XGS_ERRNO(EINVAL);

	rc = xgs_plt_find_phy_from_label(xfh->xph, label, &p);
	if (rc < 0)
		return rc;
	rc = get_ftwarm(xfh->xph, p, &cpld_name, &reg, &mask);
	if (rc < 0)
		return rc;

	rc = sem_wait(xfh->sem_ftw);
	if (rc < 0)
		return rc;

	/* Get ftwarm location and read the CPLD register */
	if (xgs_cpld_read(xfh->xch, cpld_name, reg, &val))
		goto err;

	/* Set bit indicating armed or unarmed */
	switch (action) {
	case xgs_ftw_arm_action_arm:
		val |= mask;
		break;
	case xgs_ftw_arm_action_unarm:
		val &= ~mask;
		break;
	default:
		errno = EINVAL;
		goto err;
	}

	/* Write new value back out */
	if (xgs_cpld_write(xfh->xch, cpld_name, reg, val))
		goto err;

	sem_post(xfh->sem_ftw);
	return 0;
 err:
	sem_post(xfh->sem_ftw);
	return -1;
}

/* Set a port to active mode */
int xgs_ftw_mode(struct xgs_ftw_handle *xfh, const char *label, enum xgs_ftw_bypass_mode mode)
{
	int rc;
	int p;
	int cpld_name;
	int reg;
	uint32_t mask;
	uint32_t val;

	if (!xfh)
		return XGS_ERRNO(EINVAL);

	rc = xgs_plt_find_phy_from_label(xfh->xph, label, &p);
	if (rc < 0)
		return rc;
	rc = get_ftwcmd(xfh->xph, p, &cpld_name, &reg, &mask);
	if (rc < 0)
		return rc;

	rc = sem_wait(xfh->sem_ftw);
	if (rc < 0)
		return rc;

	/* Read the CPLD register */
	if (xgs_cpld_read(xfh->xch, cpld_name, reg, &val))
		goto err;

	/* Set bit indicating enable-bypass or disable-bypass */
	switch (mode) {
	case xgs_ftw_bypass_mode_disable:
		val &= ~mask;
		val |=  (0x11111111 & mask); /* disable bypass */
		break;
	case xgs_ftw_bypass_mode_enable:
		val &= ~mask;
		val |=  (0x33333333 & mask); /* enable bypass */
		break;
	default:
		errno = EINVAL;
		goto err;
	}

	/* Write new value back out */
	if (xgs_cpld_write(xfh->xch, cpld_name, reg, val))
		goto err;

	sem_post(xfh->sem_ftw);
	return 0;
 err:
	sem_post(xfh->sem_ftw);
	return -1;
}

static int find_first_bit(uint32_t mask)
{
	int c;

	for (c = 0; mask && ((mask & 1) == 0); c++) {
		mask >>= 1;
		if (c == 32)
			break;
	}
	return c;
}

/* Get FTW port status */
int xgs_ftw_get_status(struct xgs_ftw_handle *xfh, const char *label, const char **partner,
		       enum xgs_ftw_arm_status *arm_status,
		       enum xgs_ftw_bypass_status *bypass_status)
{
	int rc;
	int p;
	int ftw_bumppair;
	int cpld_name;
	int c;
	int reg;
	int bit;
	uint32_t mask;
	uint32_t val;

	if (!xfh)
		return XGS_ERRNO(EINVAL);
	if (!label)
		return XGS_ERRNO(EINVAL);
	if (!partner)
		return XGS_ERRNO(EINVAL);

	rc = xgs_plt_find_phy_from_label(xfh->xph, label, &p);
	if (rc < 0)
		return rc;

	/* For this port, get its bumppair */
	rc = get_ftw_bump_partner(xfh->xph, p, &ftw_bumppair);

	/* If not a bumppair, we are done */
	if (rc < 0) {
		*partner = NULL;
		if (arm_status)
			*arm_status = xgs_ftw_arm_status_unarmed;
		if (bypass_status)
			*bypass_status = xgs_ftw_bypass_status_not_ftw;
		return 0;
	}

	*partner = xgs_plt_find_label_from_phy(xfh->xph, ftw_bumppair);
	if (!*partner)
		return -1;

	/* Get ftwarm to determine arm_status (armed or disarmed) */
	if (arm_status) {
		if (get_ftwarm(xfh->xph, p, &cpld_name, &reg, &mask)) /* location of status bits */
			return -1;
		if (xgs_cpld_read(xfh->xch, cpld_name, reg, &val))
			return -1;
		bit = find_first_bit(mask);
		val = (val >> bit) & 0x1;  /* ftwarm is 1 bit */
		*arm_status = ((val == 0) ? xgs_ftw_arm_status_unarmed : xgs_ftw_arm_status_armed);
	}

	/* Get ftwmode to determine bypass_status (disabled, enabled, unknown) */
	if (bypass_status) {
		if (get_ftwstatus(xfh->xph, p, &cpld_name, &reg, &mask)) /* location of status bits */
			return -1;
		bit = find_first_bit(mask);
		for (c = 0; c < 1000; c++) {
			if (xgs_cpld_read(xfh->xch, cpld_name, reg, &val))
				return -1;

			val = (val >> bit) & 0x3;  /* ftwstatus is 2 bits */
			if (val != 2)
				break;             /* Not in busy state */
		}
		*bypass_status = xgs_ftw_bypass_status_unknown;
		if (val == 2)
			return XGS_ERRNO(EBUSY);   /* Still busy after 1000 tries */
		if (val == 0)
			*bypass_status = xgs_ftw_bypass_status_disabled;
		if (val == 1)
			*bypass_status = xgs_ftw_bypass_status_enabled;
	}

	return 0;
}

struct xgs_plt_handle *xgs_ftw_get_platform_handle(struct xgs_ftw_handle *xfh)
{
	return xfh->xph;
}
