/*
 * Copyright 2019 Sophos
 */

/**
 * @file xgs_platform.h
 *
 * This is a platform API to access a simple database to keep track at
 * a low level of what hardware is available and how it is
 * interconnected. The database is an unordered list of key=value
 * pairs.  The API allows searching for a single key and the value is
 * returned. The API also allows sequencing through all of the keys in
 * the database. There are helper functions for reading and writing
 * some datatypes other than simple strings.
 *
 * The database should be generated early in boot and thereafter will
 * be read only. The platform and any phymods and nicmods will be
 * detected and the information correctly loaded into the database
 * from a program ran from the NPU rc.local.
 *
 * It is expected that in most cases the information from the database
 * will be read into an in memory structure optimized for the
 * applications use case rather than using the platform API to
 * repeatedly read the database.
 */

#ifndef __XGS_PLATFORM_H__
#define __XGS_PLATFORM_H__

#include <stdint.h>

/**
 * An opaque handle used to manage the platform API.
 */
struct xgs_plt_handle;

/**
 * The definition of a port location.
 */
struct xgs_plt_port {
	/**
	 * The deviceN number for the port.
	 */
	int device;
	/**
	 * The MAC port number for the port. This is usually a SERDES
	 * number, but can be complicated depending on the platform.
	 */
	int mac_port;
};

/**
 * The definition of a MAC address.
 */
struct xgs_plt_mac {
	/**
	 * The six bytes of MAC address.
	 */
	uint8_t b[6];
};

/**
 * Open the platform database.
 *
 * This function opens the platform database either for reading, or
 * for read/write. There can be only one writer with no other access,
 * or there can be many readers. The database should be created
 * completely in early init for the platform. The flags are the ones
 * used in the <code>open()</code> call. <code>O_RDONLY, O_RDWR</code>
 * Opening for writing with no existing database will create an empty
 * database. The readers will wait for the writer to finish and the
 * writer will fail if the database is already open for reading. All
 * set functions require the database to have been opened writable. A
 * set function will invalidate the position for the key_next
 * function.
 *
 * The platform database is a set of key=value pairs. The entries are
 * unsorted.
 *
 * @param flags The read/write flag.
 * @return The handle used for the database access on success.
 * @return NULL on failure.
 */
struct xgs_plt_handle *xgs_plt_open(int flags);

/**
 * Open a database using a filename for the database.
 *
 * This function opens a platform database with an arbitrary name.
 *
 * @param filename The name of the binary database file.
 * @param flags The read/write flag.
 * @return The handle used for the database access on success.
 * @return NULL on failure.
 */
struct xgs_plt_handle *xgs_plt_open_name(const char *filename, int flags);

/**
 * Close the platform database.
 *
 * @param xph The handle for the platform database.
 */
void xgs_plt_close(struct xgs_plt_handle *xph);

/**
 * Write a key value pair.
 *
 * The platform database must be open for writing. An existing
 * matching key will be replaced.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param value The data to associate with the key.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set(struct xgs_plt_handle *xph, const char *key, const char *value);

/**
 * Read a value associated with a key.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @return The const char pointer to the value on success.
 * @return NULL on failure.
 */
const char *xgs_plt_get(struct xgs_plt_handle *xph, const char *key);

/**
 * Read next key while walking all keys in database.
 *
 * The void pointer that ptr points to should be NULL for the first
 * access. The key_next function will step through all of the keys and
 * return NULL at the end of the database. You should not do a write
 * while stepping through the database. The behavior is undefined if
 * you do.
 *
 * @param xph The handle for the platform database.
 * @param ptr A pointer to a void pointer used to keep track of the location in the database.
 * @return The const char pointer to the next key on success.
 * @return NULL on failure or end of the database.
 */
const char *xgs_plt_key_next(struct xgs_plt_handle *xph, void **ptr);

/**
 * Read an int associated with a key.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param val The int that has been read.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_get_int(struct xgs_plt_handle *xph, const char *key, int *val);

/**
 * Write an int associated with a key.
 *
 * The platform database must be open for writing. An existing
 * matching key will be replaced.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param val The int to be associated with the key.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set_int(struct xgs_plt_handle *xph, const char *key, int val);

/**
 * Read a port associated with a key.
 *
 * A port is a structure that has a device and a mac_port.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param port The pointer to the structure to fill in with the port that has been read.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_get_port(struct xgs_plt_handle *xph, const char *key, struct xgs_plt_port *port);

/**
 * Write a port associated with a key.
 *
 * A port is a structure that has a device and a mac_port.
 *
 * The platform database must be open for writing. An existing
 * matching key will be replaced.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param port The port to be associated with the key.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set_port(struct xgs_plt_handle *xph, const char *key, const struct xgs_plt_port *port);

/**
 * Read a MAC address associated with a key.
 *
 * A mac is a structure that has 6 bytes of MAC address.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param mac The pointer to the structure to fill in with the MAC address that has been read.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_get_mac(struct xgs_plt_handle *xph, const char *key, struct xgs_plt_mac *mac);

/**
 * Write a mac associated with a key.
 *
 * A mac is a structure that has 6 bytes of MAC address.
 *
 * The platform database must be open for writing. An existing
 * matching key will be replaced.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @param mac The mac to be associated with the key.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set_mac(struct xgs_plt_handle *xph, const char *key, const struct xgs_plt_mac *mac);

/**
 * Read the prefix used to identify the sybsystem the code is running on.
 *
 * @param xph The handle for the platform database.
 * @return "npu0" on NPU and "cpu0" on X86.

 */
const char *xgs_plt_get_me(struct xgs_plt_handle *xph);

/**
 * Read a value associated with a key using the me prefix.
 *
 * @param xph The handle for the platform database.
 * @param key The key used for lookup.
 * @return The const char pointer to the value on success.
 * @return NULL on failure.
 */
const char *xgs_plt_me_get(struct xgs_plt_handle *xph, const char *key);

/**
 * Find the phy entry number associated with a label.
 *
 * @param xph The handle for the platform database.
 * @param label The label we are looking for.
 * @param phy The pointer for where to store the phy entry
 * number. This is the number in the phyX entry in the databse.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_find_phy_from_label(struct xgs_plt_handle *xph, const char *label,
				int *phy);

/**
 * Get the label given the phy entry number.
 *
 * @param xph The handle for the platform database.
 * @param phy The phy entry number.
 * @return The const char pointer to the label on success.
 * @return NULL on failure.
 */
const char *xgs_plt_find_label_from_phy(struct xgs_plt_handle *xph, int phy);

/**
 * Get the count of individual phyX entry sets in the database. It
 * found by counting the phyX.label entries.
 *
 * @param xph The handle for the platform database.
 * @return The count of phy entry sets on success.
 * @return -1 on failure.
 */
int xgs_plt_get_phy_count(struct xgs_plt_handle *xph);

struct xgs_plt_handle *xgs_plt_open_pointer(uint8_t *db);

/**
 * Clear the breakout on a QSFP port.
 *
 * This does not have an immediate effect on the database. The next
 * boot will have the breakout removed in the database.
 *
 * @param xph The handle for the platform database.
 * @param phy The phy number to change breakout mode on.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_clear_breakout(struct xgs_plt_handle *xph, int phy);

/**
 * Set the by four breakout on a QSFP or QSFP28 port.
 *
 * This does not have an immediate effect on the database. The next
 * boot will have the set removed in the database.
 *
 * @param xph The handle for the platform database.
 * @param phy The phy number to change breakout mode on.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set_breakout(struct xgs_plt_handle *xph, int phy);

/**
 * Set the by two breakout on a QSFP28 port.
 *
 * This does not have an immediate effect on the database. The next
 * boot will have the set removed in the database.
 *
 * @param xph The handle for the platform database.
 * @param phy The phy number to change breakout mode on.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_set_two_breakout(struct xgs_plt_handle *xph, int phy);

/**
 * Clear all breakouts on all QSFP ports.
 *
 * This does not have an immediate effect on the database. The next
 * boot will have the breakout removed in the database.
 *
 * @param xph The handle for the platform database.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_plt_clear_all_breakouts(struct xgs_plt_handle *xph);

/**
 * xgs-platform-init only.
 */
int xgs_create_phy_index(struct xgs_plt_handle *xph);

/**
 * Replacement for the deprecated usleep function.
 *
 *
 * @param usec The time to sleep in microseconds.
 * @return 0 on success.
 * @return -1 on failure.
 */
int xgs_usleep(unsigned int usec);

char *xgs_plt_find_devname_from_mac(const char *dbmac);
int xgs_plt_check_nic_from_devname(const char *devname, int nic);
char *xgs_plt_find_pciei_from_index(int index);

#endif
