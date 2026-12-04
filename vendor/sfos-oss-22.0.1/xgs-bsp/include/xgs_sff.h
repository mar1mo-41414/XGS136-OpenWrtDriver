/*
 * Copyright 2020 Sophos
 */

/**
 * @file xgs_sff.h
 *
 * This is an API caches SFF module data.
 *
 */

#ifndef __XGS_SFF_H__
#define __XGS_SFF_H__

#include <stdint.h>

/**
 * The size of the SFF EEPROM cache.
 */
#define XGS_SFF_EEPROM_CACHE_SIZE (256)

/**
 * The name of the posix message queue used for sff set messages.
 *
 * The sff messages have the format "sffset <phy> <pin_mask>
 * <pin_values>" where phy is the phyN number from the platform
 * database, pin_mask is number representing which pins are updating
 * and pin_values are the bits that are set to the pins. The bit
 * position in the mask and values are defined below.
 *
 * The led messages have the format "ledidentify <phy> <duration"
 * where phy is the phyN number from the platform database, duration
 * is the number of seconds to run the identify. 0 is explicity stop
 * the identify.
 */
#define XGS_SFF_MSG_Q_NAME "/xgs_sff_event"

/**
 * The maximum message size that can be sent.
 */
#define XGS_SFF_MAX_MSG_SIZE	256

/**
 * The bit to use for tx_disable in the sff set messages.
 */
#define XGS_SFF_TX_DISABLE    (0)

/**
 * The bit to use for rate_select_0 in the sff set messages.
 */
#define XGS_SFF_RATE_SELECT_0 (1)

/**
 * The bit to use for rate_select_1 in the sff set messages.
 */
#define XGS_SFF_RATE_SELECT_1 (2)

/**
 * The bit to use for lp_mode in the sff set messages.
 */
#define XGS_SFF_LP_MODE       (3)

/**
 * The stored database type for unknown.
 */
#define XGS_SFF_DB_TYPE_UNDEFINED    (0)

/**
 * The stored database type for SFP.
 */
#define XGS_SFF_DB_TYPE_SFP     (1)

/**
 * The stored database type for SFP+.
 */
#define XGS_SFF_DB_TYPE_SFPP    (2)

/**
 * The stored database type for SFP28.
 */
#define XGS_SFF_DB_TYPE_SFP28   (3)

/**
 * The stored database type for QSFP.
 */
#define XGS_SFF_DB_TYPE_QSFP    (4)

/**
 * The stored database type for QSFP28.
 */
#define XGS_SFF_DB_TYPE_QSFP28  (5)

/**
 * An opaque handle used to manage the SFF cacheing API.
 */
struct xgs_sff_handle;

/**
 * An opaque handle used to manage the SFF cacheing API.
 */
struct xgs_sff_select_handle;

/**
 * An opaque handle used to manage the SFF event API.
 */
struct xgs_sff_event_handle;

/**
 * Open an SFF device handle.
 *
 * @return The handle used for the SFF access on success.
 * @return NULL on failure.
 */
struct xgs_sff_handle *xgs_sff_open(void);

/**
 * Select a single SFF device to work with. Reads EEPROM from hardware.
 *
 * The select caches EEPROM data and the presence state. You have to
 * close and reopen to refresh the data.
 *
 * @param phy The platform phy number for the port whos module you want to get.
 * @return The handle used for the SFF access on success.
 * @return NULL on failure.
 */
struct xgs_sff_select_handle *xgs_sff_select(struct xgs_sff_handle *xsh, int phy);

/**
 * Select a single SFF device to work with. Does not read EEPROM.
 *
 * The select_open does not caches EEPROM data. You have to close and
 * reopen to refresh the data.
 *
 * @param phy The platform phy number for the port whos module you want to get.
 * @return The handle used for the SFF access on success.
 * @return NULL on failure.
 */
struct xgs_sff_select_handle *xgs_sff_select_open(struct xgs_sff_handle *xsh, int phy);

/**
 * Close the SFF device handle.
 *
 * @param xsh The handle for the SFF API.
 */
void xgs_sff_close(struct xgs_sff_handle *xsh);

/**
 * Close the SFF device handle.
 *
 * @param xsh The handle for the SFF API.
 */
void xgs_sff_select_close(struct xgs_sff_select_handle *xssh);

/**
 * Verify the checkcodes in an SFF device.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @return 1 on successful verify.
 * @return 0 on failure to verify.
 * @return -1 on error attempting to verify.
 */
int xgs_sff_verify_checkcode(struct xgs_sff_select_handle *xssh);

/**
 * Check to see if an SFF device is present.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param present The pointer to store the presence info. Pass -1 in
 * as the data to cause a reread of the pin. 1 is present, 0 is not present.
 * @return 0 no error.
 * @return -1 on error.
 */
int xgs_sff_present(struct xgs_sff_select_handle *xssh, int *present);

/**
 * Read the state of the tx_fault pin.
 *
 * The tx_fault pin is only valid for SFP, SFP+ and SFP28 modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The pointer to store the state of the pin.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_tx_fault(struct xgs_sff_select_handle *xssh, int *value);

/**
 * Read the state of the rx_los pin.
 *
 * The rx_los pin is only valid for SFP, SFP+ and SFP28 modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The pointer to store the state of the pin.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_rx_los(struct xgs_sff_select_handle *xssh, int *value);

/**
 * Set the state of the tx_disable pin.
 *
 * The tx_disable pin is only valid for SFP, SFP+ and SFP28 modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The state to set the pin to.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_tx_disable(struct xgs_sff_select_handle *xssh, int value);

/**
 * Set the state of the rate_select_1 pin.
 *
 * The rate_select_1 (somtimes AS1) pin is only valid for some SFP, SFP+ and SFP28 modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The state to set the pin to.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_rate_select_1(struct xgs_sff_select_handle *xssh, int value);

/**
 * Set the state of the rate_select_0 pin.
 *
 * The rate_select_0 (somtimes AS0) pin is only valid for some SFP, SFP+ and SFP28 modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The state to set the pin to.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_rate_select_0(struct xgs_sff_select_handle *xssh, int value);

/**
 * Set the state of the lp_mode pin.
 *
 * The lp_mode (low power mode) pin is only valid for QSFPs.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The state to set the pin to.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_lp_mode(struct xgs_sff_select_handle *xssh, int value);

/**
 * Set the state of the reset pin.
 *
 * The reset pin is only valid for QSFPs.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The state to set the pin to.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_reset(struct xgs_sff_select_handle *xssh, int value);

/**
 * Read the state of the irq pin.
 *
 * The irq pin is only valid for QSFP modules.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @param value The pointer to store the state of the pin.
 * @return 0 no error.
 * @return -1 on error. errno == ENOTSUP means no entry for this pin.
 */
int xgs_sff_irq(struct xgs_sff_select_handle *xssh, int *value);

/**
 * Get the vendor name.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @return Pointer to the vendor info on no error.
 * @return NULL on error.
 */
const char *xgs_sff_get_vendor_name(struct xgs_sff_select_handle *xssh);

/**
 * Get the vendor part number.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @return Pointer to the vendor info on no error.
 * @return NULL on error.
 */
const char *xgs_sff_get_vendor_pn(struct xgs_sff_select_handle *xssh);

/**
 * Get the vendor serial number.
 *
 * @param xssh The handle for the SFF cache for a single module.
 * @return Pointer to the vendor info on no error.
 * @return NULL on error.
 */
const char *xgs_sff_get_vendor_sn(struct xgs_sff_select_handle *xssh);

/**
 * Setup to start monitoring SFF insert and removal events.
 *
 * Only one process can be monitoring events on the whole system.
 *
 * @return Pointer to the event handle on no error.
 * @return NULL on error.
 */
struct xgs_sff_event_handle *xgs_sff_start_event_monitoring(void);

/**
 * Stop monitoring SFF events.
 *
 * @param xseh The handle for the SFF event API.
 */
void xgs_sff_stop_event_monitoring(struct xgs_sff_event_handle *xseh);

/**
 * Read the event register and get the associated data.
 *
 * There are a possible three event registers in the system. 0 is for
 * the baseboard, 1 and 2 are for phymods. All three event registers
 * should be read about four times a second when monitoring events. If
 * there are no phymods present or possible the function call will
 * return 0 with a count of 0. For platforms with the SFP connected to
 * gpio pins the API synthesizes an event register. Do not attempt to
 * free the phy list. The stop call will handle that.
 *
 * @param xseh The handle for the SFF event API.
 * @param rd The event register to read.
 * @param events The event bits returned. 1 is something happened and
 * 0 is no change.
 * @param presence The presence bits returned. 1 is present and 0 is
 * not present.
 * @param count The count of used bits/phys returned.
 * @param phys The list of phys that correspond with the bits.
 * @return 0 no error.
 * @return -1 on error with errno set.
 */
int xgs_sff_read_events(struct xgs_sff_event_handle *xseh, int rd, uint32_t *events, uint32_t *presence, int *count, int **phys);

/**
 * xgs-sff-event internal function.
 */
int xgs_sff_event_next(struct xgs_sff_handle *xsh, int phy);

/**
 * xgs-sff-event internal function.
 */
int xgs_sff_event_end(struct xgs_sff_handle *xsh);

/**
 * xgs-sff-event internal function.
 */
int xgs_sff_get_present_p(struct xgs_sff_handle *xsh, int phy, int **present_p);

/**
 * xgs-sff-event internal function.
 */
int xgs_sff_get_cache_p(struct xgs_sff_handle *xsh, int phy, uint8_t **cache_p);

/**
 * xgs-sff-event internal function.
 */
int xgs_sff_write_cache_file(int phy, int present, uint8_t *cache);

/**
 * Read the cached SFF presence and EEPROM contents.
 *
 * SFPs and SFP+s cache 128 bytes of the EEPROM and QSPs cache 256
 * bytes of the EEPROM. The cache always has XGS_SFF_EEPROM_CACHE_SIZE
 * bytes.
 *
 * @param phy The phyN number from the platform database to get information on.
 * @param present The int pointer to store the SFF presence.
 * @param cache The uint8_ pointer to store the SFF EEPROM contents.
 * @return 0 no error.
 * @return -1 on error.
 */
int xgs_sff_read_cache_file(int phy, int *present, uint8_t *cache);

/**
 * Determine 25G defaults for a port considering the module that's inserted.
 *
 * This should only be called for 25G/50G/100G capable ports.
 *
 * @param phy The phyN number from the platform database.
 * @param label The pointer to the phy label from the platform database.
 * @param present The int pointer with the SFF presence.
 * @param cache The uint8_ pointer with the SFF EEPROM contents.
 * @return string with default message no error.
 * @return NULL on error.
 */
const char *xgs_sff_25g_defaults(int phy, const char *label, int present, uint8_t *cache);

/**
 * Fetch the cached platform database type.
 *
 * @param xssh The handle for the SFF API.
 * @param type The int pointer to store the type.
 * @return 0 no error.
 * @return -1 on error.
 */
int xgs_sff_db_type(struct xgs_sff_select_handle *xssh, int *type);

int xgs_sff_init_pins(struct xgs_sff_handle *xsh, int phy, int speed);
#ifndef __x86_64__
int xgs_sff_set_sff_rd(int phy, int index, int lane);
int xgs_sff_leddisable(int phy, int disable);
#endif
int sff_i2c_rs(struct xgs_sff_select_handle *xssh, int value);

#endif
