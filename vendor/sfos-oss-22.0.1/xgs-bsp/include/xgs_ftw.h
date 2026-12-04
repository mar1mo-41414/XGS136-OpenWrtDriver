/*
 * Copyright 2019 Sophos
 *
 * @file          xgs_ftw.h
 * @brief         Headers for Fail-to-Wire
 *
 */
#ifndef __XGS_FTW_H__
#define __XGS_FTW_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the Fail To Wire API.
 */
struct xgs_ftw_handle;

enum xgs_ftw_watchdog_timer_status {
	xgs_ftw_watchdog_timer_status_armed = 0, /* Armed */
	xgs_ftw_watchdog_timer_status_disabled,  /* Disabled */
	xgs_ftw_watchdog_timer_status_timedout   /* Timed out */
};

enum xgs_ftw_reason {
	xgs_ftw_reason_no_failover = 0
};

enum xgs_ftw_arm_action {
	xgs_ftw_arm_action_arm = 0,
	xgs_ftw_arm_action_unarm
};

enum xgs_ftw_bypass_mode {
	xgs_ftw_bypass_mode_disable = 0,
	xgs_ftw_bypass_mode_enable
};

enum xgs_ftw_arm_status {
	xgs_ftw_arm_status_armed = 0,
	xgs_ftw_arm_status_unarmed
};

enum xgs_ftw_bypass_status {
	xgs_ftw_bypass_status_disabled = 0, /* disabled-bypass */
	xgs_ftw_bypass_status_enabled,      /* enabled-bypass */
	xgs_ftw_bypass_status_unknown,      /* Unknown */
	xgs_ftw_bypass_status_not_ftw       /* Port is not a relay FTW bump pair */
};

/**
 * Open the FTW API handle.
 *
 * This function opens the FTW API handle. The handle is used for all
 * FTW access.
 *
 * @return The handle used for the database access on success.
 * @return NULL on failure.
 */
struct xgs_ftw_handle *xgs_ftw_open(void);

/**
 * Close the FTW API handle.
 *
 * @param xfh The handle for the platform database.
 */
void xgs_ftw_close(struct xgs_ftw_handle *xfh);

/**
 * Enable the watchdog timer
 * @xfh  - in: The ftw handle.
 * @time - in: time in seconds
 */
int xgs_ftw_arm_watchdog_timer(struct xgs_ftw_handle *xfh, int timeout);

/**
 * Disable the watchdog timer
 * @xfh  - in: The ftw handle.
 */
int xgs_ftw_disable_watchdog_timer(struct xgs_ftw_handle *xfh);

/**
 * Reset watchdog timer preventing timeout
 * @xfh  - in: The ftw handle.
 */
int xgs_ftw_tickle_watchdog_timer(struct xgs_ftw_handle *xfh);

/**
 * Status of watchdog timer
 * @xfh          - in:  The ftw handle.
 * @status       - out: watchdog status
 * @failure_type - out: what triggered FTW
 */
int xgs_ftw_watchdog_timer_status(struct xgs_ftw_handle *xfh, enum xgs_ftw_watchdog_timer_status *status,
				  uint32_t *ftw_trigger);

/**
 * Arm the FTW port
 * @xfh        - in: The ftw handle.
 * @label      - in: external label for the port.
 * @action     - in: arm or unsarm the port
 */
int xgs_ftw_arm(struct xgs_ftw_handle *xfh, const char *label, enum xgs_ftw_arm_action action);

/**
 * Set a port to active mode
 * Pkts will be delivered to the NPU
 * @xfh        - in: The ftw handle.
 * @label      - in: external label for the port.
 * @mode       - in: set enable-bypass or disable-bypass
 */
int xgs_ftw_mode(struct xgs_ftw_handle *xfh, const char *label, enum xgs_ftw_bypass_mode mode);

/**
 * Get FTW get status
 * @xfh         -  in: The ftw handle.
 * @label       -  in: external label for the port.
 * @partner     - out: external label of bump partner
 * @arm_status  - out: Status of FTW arm
 * @mode_status - out: Mode of FTW port
 */
int xgs_ftw_get_status(struct xgs_ftw_handle *xfh, const char *label, const char **partner,
		       enum xgs_ftw_arm_status *arm_status,
		       enum xgs_ftw_bypass_status *bypass_status);

/**
 * Get the platform handle used in the FTW API.
 *
 * @param xfh The handle for the FTW API.
 * @return The handle for the platform database.
 * @return NULL on failure.
 */
struct xgs_plt_handle *xgs_ftw_get_platform_handle(struct xgs_ftw_handle *xfh);

#endif
