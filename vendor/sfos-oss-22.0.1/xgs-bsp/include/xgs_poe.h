/**
 * Copyright  2019 Sophos
 * @file xgs_poe.h
 * @brief File containing APIs for Powe Over Ethernet (POE) confiuration
 *
 * This file lists the APIs available for configuring Power Over Ethernet (PoE)
 * on a per module (Power Supply Entity) and per port basis. The
 * features that can be configured includes the power allocation limits and
 * port priorities. Some of the features that can be obtained with these APIs
 * are power, volatge and current consumption.
 */

#ifndef __XGS_POE__
#define __XGS_POE__

#include <stdint.h>

#define XGS_POE_MAX_PORTS_PER_MODULE 4

/**
 * An opaque handle used to manage the POE API.
 */
struct xgs_poe_handle;

/**
 * The module information struct can be used to obtain information
 * about a PSE module in terms of module status and power
 */
struct xgs_poe_module_info {
	uint8_t mod_status; /**< The module status */
	uint32_t allocated_pse_power_budget; /**<The allocated power budget in mW*/
	uint32_t power_budget; /**<The maximum power budget in mW*/
	uint32_t consumed_pse_power;  /**<The consumed power budget in mW */
	uint32_t guard_band; /**<The guard band for the module in mW*/
	uint8_t mod_type;
};

/**
 * The port information struct can be used to obtain information
 * about a PSE module port in terms of detection and classification, power
 * limit, consumed power etc.
 */
struct xgs_poe_port_info {
	uint8_t power_enabled;  /**< Field to indicate if power is enabled on the port*/
	uint8_t power_good;    /**< Field to indicate if power is faulted on the port*/
	uint8_t detection_status; /**<Result of port detection */
	uint8_t detection_valid; /**<Validity of detection status */
	uint8_t classified_power_class; /**<The status of classification of the port */
	uint8_t classification_valid; /**<Validity of classification status */
	uint8_t priority; /**<The priority of the port */
	uint32_t allocated_power_limit; /**<The power allocation limit for the port in mW */
	uint32_t instantaneous_consumed_power; /**<The instantaneous power consumption of the port in mW*/
	uint32_t instantaneous_current; /**<The instantaneous current consumption of the port in mA */
	uint32_t instantaneous_voltage; /**<The instantaeous voltage consumption of the port in mV */
	uint8_t mod_type;
};

/**
 * An enumeration of the PoE port priorities
 * HIGH=0
 * MEDIUM=1
 * LOW=2
 */
typedef enum xgs_poe_port_priority {
	HIGH,
	MEDIUM,
	LOW
} port_priority;

/**
 * An enumeration of the PoE port power setting
 * ON=0
 * OFF=1
 * RESET=2
 */
typedef enum xgs_poe_port_control {
	ON,
	OFF,
	RESET
} port_control;

struct xgs_poe_module_ports {
	const char *port[XGS_POE_MAX_PORTS_PER_MODULE];
};

/**
 * Open the POE handle.
 *
 * This function opens the POE API handle. The handle is used for all
 * POW API accesses.
 *
 * @return The handle used for the POE API access on success.
 * @return NULL on failure.
 */
struct xgs_poe_handle *xgs_poe_open(void);

/**
 * Close the POE API handle.
 *
 * @param xpoeh The handle for the POE API.
 */
void xgs_poe_close(struct xgs_poe_handle *xpoeh);

/**
 * @brief Get information about a PSE module
 *
 * @param xpoeh a POE handle
 * @param mod_id the module id
 * @param mod_info an object of struct xgs_poe_module_info
 * @return value 0 on success
 */
int xgs_poe_module_get_info(struct xgs_poe_handle *xpoeh, uint16_t mod_id, struct xgs_poe_module_info *mod_info);

/**
 * @brief Get a list of ports on a PSE module
 *
 * @param xpoeh a POE handle
 * @param mod_id the module id
 * @param ports a pointer to an array of ports
 * @param count the number of ports
 * @return value 0 on success
 */
int xgs_poe_module_get_ports(struct xgs_poe_handle *xpoeh, uint16_t mod_id, struct xgs_poe_module_ports *ports, int *count);

/**
 * @brief Get a list of modules in the system
 *
 * @param xpoeh a pointer to POE handle
 * @param mod_id the module id list
 * @param count the number of modules
 * @return value 0 on success
 */
int xgs_poe_module_get_modules(struct xgs_poe_handle *xpoeh, const uint16_t **mod_id, int *count);

/**
 * @brief Set the guard band for a PSE module
 *
 * The guard band is a configurable narrow band of power that tells a user that the
 * system is approaching its allocated budget. By default it is configured
 * to be 10% of the module power budget so its value is 6W. The guard band
 * also affects the max POE led that indicates the current power status of
 * the module. The max POE led will be:
 * OFF if the current power consumption is <= (power budget - guard band)
 * ON if power budget >= current power consumption > (power budget - guard band)
 * BLINKING if current power consumption > power budget
 *
 * The hardware may be restricted to resolutions coarser than milliWatts, for
 * example 1W resolution.
 *
 * @param xpoeh a POE handle
 * @param mod_id The module id of the PSE module
 * @param band_width The width of the guard band in mW
 * @return 0 on success
 */
int xgs_poe_module_set_guard_band(struct xgs_poe_handle *xpoeh, uint16_t mod_id, uint32_t band_width);

/**
 * @brief Get information about a PSE module port
 *
 * @param xpoeh a POE handle
 * @param port the port label
 * @param port_info an object of struct xgs_poe_port_info
 * @return value 0 on success
 */
int xgs_poe_port_get_info(struct xgs_poe_handle *xpoeh, const char *port, struct xgs_poe_port_info *port_info);

/**
 * @brief Get all POE ports on the system
 * @param xpoeh a POE handle
 * @param ports a list to be populated with the port labels
 * @param port_count the total number of POE ports found on the system
 * @return value 0 on success
 */
int xgs_poe_get_all_ports(struct xgs_poe_handle *s, const char ***ports, int *port_count);

/**
 * @brief Enable power on a POE port
 *
 * Enable the POE capabilities on a port. Unless a port is
 * enabled, it will not be able to deliver power to the Powered
 * Devices (PDs). All ports are enabled by default.
 *
 * @param xpoeh a POE handle
 * @param port the port label
 * @param control the power setting for the port
 * @return 0 on success
 */
int xgs_poe_port_control(struct xgs_poe_handle *xpoeh, const char *port, port_control control);

/**
 * @brief Set the priority of a POE port
 *
 * Set the priority for a given port. The port priorities can be one
 * of the following:
 * 0 - High Priority
 * 1 - Medium Priority
 * 2 - Low Priority
 * In case of a power management event such as exceeding the module budget,
 * the power will be disabled on the port with the lowest priority. In case more than one
 * port has the same priority, the ports are handled in the order of their
 * position. By default, all the priorities are set to low.
 *
 * @param xpoeh a POE handle
 * @param port the port label
 * @param priority the priority of the port
 * @return 0 on success
 */
int xgs_poe_port_set_priority(struct xgs_poe_handle *xpoeh, const char *port, port_priority priority);

/**
 * @brief Set the power limit for a port
 *
 * This API lets a user limit the power allocation for a
 * port. This limit works independent of the total power
 * budget as long as it is less than the total power budget.
 * When this limit is exceeded, the power on the port is disabled.
 * It is also automatically enabled when the power consumption on
 * the port drops to atmost this limit.
 *
 * The hardware may be restricted to resolutions coarser than milliWatts, for
 * example 1W resolution.
 *
 * @param xpoeh a POE handle
 * @param port the port label
 * @param power the port power limit in mW
 * @return 0 on success
 */
int xgs_poe_port_set_power_limit(struct xgs_poe_handle *xpoeh, const char *port, uint32_t power);

/**
 * @brief Get the power status for a port
 *
 * This API can be used to check if power is enabled and if good on a port.
 * This is a good indicator of a power status change as in to check if a
 * device is plugged or unplugged, provided the power on the port is enabled.
 *
 * power_good and power_enabled, each, will return 0 if not good, 1 otherwise
 *
 * @param xpoeh a POE handle
 * @param port the port label
 * @param power_enabled indicates if power is enabled on a port
 * @param power_good indicates if the enabled power is good on a port
 * @return 0 on success
 *
 */
int xgs_poe_port_get_power_status(struct xgs_poe_handle *s, const char *port, uint8_t *power_enabled, uint8_t *power_good);

int xgs_poe_port_get_power_mode(struct xgs_poe_handle *xpoeh, const char *port, int *mode);
int xgs_poe_port_set_power_mode(struct xgs_poe_handle *xpoeh, const char *port, int mode);

#endif /* __XGS_POE__ */
