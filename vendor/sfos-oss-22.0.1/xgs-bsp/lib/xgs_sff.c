/*
 * Copyright Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/file.h>
#include <fcntl.h>
#include <semaphore.h>
#include <errno.h>
#include <string.h>
#include <gpiod.h>
#include <mqueue.h>

#include "xgs_sff.h"
#include "xgs_i2c.h"
#include "xgs_platform.h"
#include "xgs_platform_internal.h"
#include "xgs_cpld.h"

#define SFF_SLEN           16

#define SFFEVENT_RESOURCE "/tmp/lock.sffevent"

struct xgs_sff_pin_cache {
	int type;
	int invert;
	int cpld_name;
	int cpld_reg;
	int cpld_bit;
	int gpio_chip;
	int gpio_pin;
};

struct xgs_sff_cache_entry {
	int bus;
	int sff_num_type;
	int present;
	uint8_t sff_type;
	uint8_t *cache;
	uint8_t db_sff_type;
	struct xgs_sff_pin_cache pc_present;
	struct xgs_sff_pin_cache pc_tx_fault;
	struct xgs_sff_pin_cache pc_los;
	struct xgs_sff_pin_cache pc_irq;
	struct xgs_sff_pin_cache pc_tx_disable;
	struct xgs_sff_pin_cache pc_rate_select_0;
	struct xgs_sff_pin_cache pc_rate_select_1;
	struct xgs_sff_pin_cache pc_lp_mode;
	struct xgs_sff_pin_cache pc_reset;
	struct xgs_sff_pin_cache pc_modsel;
};

struct xgs_sff_handle {
	int phy_count;
	struct xgs_sff_cache_entry *ce;
	struct xgs_cpld_handle *xch;
	int last_cpld_name;
};

struct xgs_sff_select_handle {
	struct xgs_sff_handle *xsh;
	int phy;
	struct xgs_sff_cache_entry *ce;
	char vendor_name[SFF_SLEN + 1];
	char vendor_pn[SFF_SLEN + 1];
	char vendor_sn[SFF_SLEN + 1];
};

struct event_reg {
	int cpld_name;
	int reg;
	int shift;
	int used;
	int mask;
	int phys[16];
};

struct xgs_sff_event_handle {
	int sem_event;
	struct xgs_cpld_handle *xch;
	struct event_reg rd[3];
	uint32_t gpio_last_state;
	struct xgs_sff_pin_cache entries[2];
};

#define SFF_ID_SFP              (3)
#define SFF_ID_QSFP1            (0xc)
#define SFF_ID_QSFP2            (0xd)
#define SFF_ID_QSFP28           (0x11)

#define SFF_8436_PAGESELECT	127
#define SFF_8436_VENDOR		148
#define SFF_8436_VENDOR_OUI	165
#define SFF_8436_VENDOR_PN	168
#define SFF_8436_CC_BASE	191
#define SFF_8436_CC_BASE_START	128
#define SFF_8436_CC_BASE_END	190
#define SFF_8436_VENDOR_SN	196
#define SFF_8436_DATECODE	212
#define SFF_8436_CC_EXT		223
#define SFF_8436_CC_EXT_START	192
#define SFF_8436_CC_EXT_END	222

#define SFF_8431_VENDOR         20
#define SFF_8431_VENDOR_OUI     37
#define SFF_8431_VENDOR_PN      40
#define SFF_8431_CC_BASE        63
#define SFF_8431_CC_BASE_START  0
#define SFF_8431_CC_BASE_END    62
#define SFF_8431_VENDOR_SN      68
#define SFF_8431_DATECODE       84
#define SFF_8431_CC_EXT         95
#define SFF_8431_CC_EXT_START   64
#define SFF_8431_CC_EXT_END     94

#define PT_GPIO 1
#define PT_CPLD 2

#ifndef __x86_64__
int xgs_sff_set_sff_rd(int phy, int index, int lane)
{
	int rc = 0;
	int count;
	char buffer[XGS_SFF_MAX_MSG_SIZE];
	mqd_t qd_server = -1;

	count = snprintf(buffer, sizeof(buffer), "sffsetrd %d %d %d", phy, index, lane);
	if ((unsigned int)count >= sizeof(buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	qd_server = mq_open(XGS_SFF_MSG_Q_NAME, O_WRONLY);
	if (qd_server == -1) {
		rc = -1;
		goto exit;
	}
	rc = mq_send(qd_server, buffer, count + 1, 0);
	if (rc < 0)
		goto exit;

exit:
		if (qd_server > -1)
			mq_close(qd_server);
	return rc;
}

int xgs_sff_leddisable(int phy, int disable)
{
	int rc = 0;
	int count;
	char buffer[XGS_SFF_MAX_MSG_SIZE];
	mqd_t qd_server = -1;

	count = snprintf(buffer, sizeof(buffer), "leddisable %d %d", phy, disable);
	if ((unsigned int)count >= sizeof(buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	qd_server = mq_open(XGS_SFF_MSG_Q_NAME, O_WRONLY);
	if (qd_server == -1) {
		rc = -1;
		goto exit;
	}
	rc = mq_send(qd_server, buffer, count + 1, 0);
	if (rc < 0)
		goto exit;

exit:
		if (qd_server > -1)
			mq_close(qd_server);
	return rc;
}
#endif

static int pin_entry_decode(const char *entry, struct xgs_sff_pin_cache *pc)
{
	int rc = 0;
	int count;
	char cpld_name_c;

	pc->invert = 0;
	if (entry[0] == '-') {
		pc->invert = 1;
		entry++;
	}
	count = sscanf(entry, "cpld:%i.%i", &pc->cpld_reg, &pc->cpld_bit);
	if (count == 2) {
		pc->type = PT_CPLD;
		pc->cpld_name = 0;
		goto exit;
	}
	count = sscanf(entry, "cpld%c:%i.%i", &cpld_name_c, &pc->cpld_reg, &pc->cpld_bit);
	if (count == 3) {
		pc->type = PT_CPLD;
		pc->cpld_name = cpld_name_c;
		goto exit;
	}
	count = sscanf(entry, "gpio:%i:%i", &pc->gpio_chip, &pc->gpio_pin);
	if (count == 2) {
		pc->type = PT_GPIO;
		goto exit;
	}
	rc = -1;
	errno = EINVAL;
exit:
	return rc;
}

static int pin_get_cpld(struct xgs_cpld_handle *xch, const struct xgs_sff_pin_cache *pc, int *val)
{
	int rc = 0;
	uint32_t data;

	rc = xgs_cpld_read(xch, pc->cpld_name, pc->cpld_reg, &data);
	if (rc < 0)
		goto exit;
	*val = ((data >> pc->cpld_bit) & 1) ^ pc->invert;
	rc = 0;
exit:
	return rc;
}

int pin_get_gpio(const struct xgs_sff_pin_cache *pc, int *val)
{
	int rc = 0;
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line = NULL;

	chip = gpiod_chip_open_by_number(pc->gpio_chip);
	if (!chip) {
		rc = -1;
		goto exit;
	}
	line = gpiod_chip_get_line(chip, pc->gpio_pin);
	if (!line) {
		rc = -1;
		goto exit;
	}
	rc = gpiod_line_request_input(line, "xgs_pin");
	if (rc < 0)
		goto exit;
	rc = gpiod_line_get_value(line);
	if (rc < 0)
		goto exit;
	*val = (rc & 1) ^ pc->invert;
	rc = 0;

exit:
	if (line)
		gpiod_line_release(line);
	if (chip)
		gpiod_chip_close(chip);

	return rc;
}

static int pin_get(struct xgs_cpld_handle *xch, const struct xgs_sff_pin_cache *pc, int *val)
{
	int rc;

	if (pc->type == PT_CPLD) {
		rc = pin_get_cpld(xch, pc, val);
		goto exit;
	}
	rc = pin_get_gpio(pc, val);
exit:
	return rc;
}

static int pin_set_cpld(struct xgs_cpld_handle *xch, const struct xgs_sff_pin_cache *pc, int val)
{
	int rc = 0;
	uint32_t data;

	val &= 1;
	rc = xgs_cpld_read(xch, pc->cpld_name, pc->cpld_reg, &data);
	if (rc < 0)
		goto exit;
	data &= ~((uint32_t)1 << pc->cpld_bit);
	data |= ((uint32_t)val ^ pc->invert) << pc->cpld_bit;
	rc = xgs_cpld_write(xch, pc->cpld_name, pc->cpld_reg, data);
	if (rc < 0)
		goto exit;
exit:
	return rc;
}

static int pin_set_gpio(const struct xgs_sff_pin_cache *pc, int val)
{
	int rc = 0;
	struct gpiod_chip *chip = NULL;
	struct gpiod_line *line = NULL;
	int defval;

	defval = (val & 1) ^ pc->invert;
	chip = gpiod_chip_open_by_number(pc->gpio_chip);
	if (!chip) {
		rc = -1;
		goto exit;
	}
	line = gpiod_chip_get_line(chip, pc->gpio_pin);
	if (!line) {
		rc = -1;
		goto exit;
	}
	rc = gpiod_line_request_output(line, "xgs_pin", defval);
	if (rc < 0)
		goto exit;
	rc = 0;

exit:
	if (line)
		gpiod_line_release(line);
	if (chip)
		gpiod_chip_close(chip);

	return rc;
}

static int pin_set(struct xgs_cpld_handle *xch, const struct xgs_sff_pin_cache *pc, int val)
{
	int rc;

	if (pc->type == PT_CPLD) {
		rc = pin_set_cpld(xch, pc, val);
		goto exit;
	}
	rc = pin_set_gpio(pc, val);
exit:
	return rc;
}

static int verify_sff_checkcode(struct xgs_sff_select_handle *xssh, uint8_t offs, uint32_t len, uint8_t expected_cc)
{
	int rc = 0;
	uint32_t i;
	uint8_t calc;
	int not_all_zero;

	not_all_zero = 0;
	calc = 0;
	for (i = 0; i < len; i++) {
		not_all_zero |= xssh->ce->cache[i + offs];
		calc += xssh->ce->cache[i + offs];
	}
	if (calc == expected_cc && not_all_zero)
		rc = 1;

	return rc;
}

static int sff_get(struct xgs_plt_handle *xph, int phy, struct xgs_sff_cache_entry *ce)
{
	int rc = 0;
	int addr;
	char key[128];
	const char *me;
	const char *sff_line;
	const char *type;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.sff", me, phy);
	rc = xgs_plt_get_int(xph, key, &ce->sff_num_type);
	if (rc < 0)
		goto exit;
	ce->db_sff_type = XGS_SFF_DB_TYPE_UNDEFINED;
	snprintf(key, sizeof(key), "%s.phy%d.type", me, phy);
	type = xgs_plt_get(xph, key);
	if (type) {
		if (!strcmp(type, "SFP"))
			ce->db_sff_type = XGS_SFF_DB_TYPE_SFP;
		else if (!strcmp(type, "SFP+"))
			ce->db_sff_type = XGS_SFF_DB_TYPE_SFPP;
		else if (!strcmp(type, "SFP28"))
			ce->db_sff_type = XGS_SFF_DB_TYPE_SFP28;
		else if (!strcmp(type, "QSFP"))
			ce->db_sff_type = XGS_SFF_DB_TYPE_QSFP;
		else if (!strcmp(type, "QSFP28"))
			ce->db_sff_type = XGS_SFF_DB_TYPE_QSFP28;
	}
	snprintf(key, sizeof(key), "%s.phy%d.SFF-%d", me, phy, ce->sff_num_type);
	sff_line = xgs_plt_get(xph, key);
	if (!sff_line) {
		rc = -1;
		goto exit;
	}
	rc = sscanf(sff_line, "i2c1:%i:%i", &ce->bus, &addr);
	if (rc != 2) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (addr != 0x50) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
exit:
	return rc;
}

static int qsfp_select(struct xgs_sff_select_handle *xssh)
{
	int rc = 0;
	int p;
	int phy_count;
	int bus;

	phy_count = xssh->xsh->phy_count;
	bus = xssh->ce->bus;
	for (p = 0; p < phy_count; p++)
		if (p != xssh->phy && xssh->xsh->ce[p].bus == bus) {
			/* deselect the QSFP */
			rc = pin_set(xssh->xsh->xch, &xssh->xsh->ce[p].pc_modsel, 0);
			if (rc < 0)
				goto exit;
		}

	/* Select this QSFP */
	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_modsel, 1);
exit:
	return rc;
}

int sff_i2c_rs(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;
	struct xgs_i2c_handle *xih = NULL;
	uint8_t data;

	xih = xgs_i2c_open(xssh->ce->bus);
	if (!xih)
		goto exit;
	rc = xgs_i2c_read(xih, 0x51, 110, &data);
	if (rc < 0)
		goto exit;
	data &= ~BIT(3);
	if (value)
		data |= BIT(3);
	rc = xgs_i2c_write(xih, 0x51, 110, data);
	if (rc < 0)
		goto exit;
	rc = xgs_i2c_read(xih, 0x51, 118, &data);
	if (rc < 0)
		goto exit;
	data &= ~BIT(3);
	if (value)
		data |= BIT(3);
	rc = xgs_i2c_write(xih, 0x51, 118, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	if (xih)
		xgs_i2c_close(xih);
	return rc;
}

static int sff_present(struct xgs_sff_select_handle *xssh)
{
	int rc = 0;

	rc = pin_get(xssh->xsh->xch, &xssh->ce->pc_present, &xssh->ce->present);
	return rc;
}

static int sff_select(struct xgs_sff_select_handle *xssh)
{
	int rc = 0;

	rc = sff_present(xssh);
	if (rc < 0)
		goto exit;
	if (!xssh->ce->present) {
		rc = 0;
		goto exit;
	}
	if (xssh->ce->sff_num_type == 8436) {
		rc = qsfp_select(xssh);
		if (rc < 0)
			goto exit;
	}
exit:
	return rc;
}

static void sff_chomp(char *s)
{
	int i;

	i = SFF_SLEN;
	while (i > 0)
		if (s[i] != ' ' && s[i] != 0) {
			i = 0;
		} else {
			s[i] = 0;
			i--;
		}
}

static int get_pin_info(struct xgs_plt_handle *xph, int phy, char *kv, struct xgs_sff_pin_cache *pc)
{
	int rc = 0;
	const char *me;
	const char *val;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.pin.%s", me, phy, kv);
	val = xgs_plt_get(xph, key);
	if (!val) {
		rc = -1;
		errno = ENOENT;
		goto exit;
	}
	rc = pin_entry_decode(val, pc);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int get_pins_info(struct xgs_plt_handle *xph, int phy, struct xgs_sff_cache_entry *ce)
{
	int rc = 0;

	rc = get_pin_info(xph, phy, "present", &ce->pc_present);
	if (rc < 0)
		goto exit;
	get_pin_info(xph, phy, "tx_fault", &ce->pc_tx_fault);
	get_pin_info(xph, phy, "rx_los", &ce->pc_los);
	get_pin_info(xph, phy, "irq", &ce->pc_irq);
	get_pin_info(xph, phy, "tx_disable", &ce->pc_tx_disable);
	get_pin_info(xph, phy, "rate_select_0", &ce->pc_rate_select_0);
	get_pin_info(xph, phy, "rate_select_1", &ce->pc_rate_select_1);
	get_pin_info(xph, phy, "lp_mode", &ce->pc_lp_mode);
	get_pin_info(xph, phy, "reset", &ce->pc_reset);
	get_pin_info(xph, phy, "modsel", &ce->pc_modsel);
	rc = 0;
exit:
	return rc;
}

void xgs_sff_close(struct xgs_sff_handle *xsh)
{
	int p;

	if (xsh) {
		if (xsh->xch)
			xgs_cpld_close(xsh->xch);
		if (xsh->ce) {
			for (p = 0; p < xsh->phy_count; p++)
				if (xsh->ce[p].cache)
					free(xsh->ce[p].cache);
			free(xsh->ce);
		}
		free(xsh);
	}
}

struct xgs_sff_handle *xgs_sff_open(void)
{
	int rc;
	int serrno;
	int p;
	int open_cpld = 0;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_sff_handle *xsh = NULL;

	xsh = calloc(1, sizeof(struct xgs_sff_handle));
	if (!xsh)
		goto error_exit;
	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;
	xsh->phy_count = xgs_plt_get_phy_count(xph);
	xsh->ce = calloc(xsh->phy_count, sizeof(struct xgs_sff_cache_entry));
	if (!xsh->ce)
		goto error_exit;
	for (p = 0; p < xsh->phy_count; p++) {
		rc = sff_get(xph, p, &xsh->ce[p]);
		if (rc < 0)
			continue;
		xsh->ce[p].cache = calloc(XGS_SFF_EEPROM_CACHE_SIZE, sizeof(uint8_t));
		if (!xsh->ce[p].cache)
			goto error_exit;
		rc = get_pins_info(xph, p, &xsh->ce[p]);
		if (rc < 0)
			goto error_exit;
	}
	for (p = 0; p < xsh->phy_count; p++) {
		if (xsh->ce[p].pc_present.type == PT_CPLD)
			open_cpld = 1;
	}
	if (open_cpld) {
		xsh->xch = xgs_cpld_open();
		if (!xsh->xch)
			goto error_exit;
	}
	goto exit;

error_exit:
	serrno = errno;
	if (xph)
		xgs_plt_close(xph);
	xgs_sff_close(xsh);
	xsh = NULL;
	errno = serrno;
exit:
	return xsh;
}

void xgs_sff_select_close(struct xgs_sff_select_handle *xssh)
{
	if (xssh)
		free(xssh);
}

static void cpy_vendor_info(struct xgs_sff_select_handle *xssh)
{
	if (!xssh)
		return;
	if (xssh->ce->sff_type == SFF_ID_SFP) {
		memcpy(xssh->vendor_name, xssh->ce->cache + SFF_8431_VENDOR, SFF_SLEN);
		memcpy(xssh->vendor_pn, xssh->ce->cache + SFF_8431_VENDOR_PN, SFF_SLEN);
		memcpy(xssh->vendor_sn, xssh->ce->cache + SFF_8431_VENDOR_SN, SFF_SLEN);
	} else {
		memcpy(xssh->vendor_name, xssh->ce->cache + SFF_8436_VENDOR, SFF_SLEN);
		memcpy(xssh->vendor_pn, xssh->ce->cache + SFF_8436_VENDOR_PN, SFF_SLEN);
		memcpy(xssh->vendor_sn, xssh->ce->cache + SFF_8436_VENDOR_SN, SFF_SLEN);
	}
	sff_chomp(xssh->vendor_name);
	sff_chomp(xssh->vendor_pn);
	sff_chomp(xssh->vendor_sn);
}

struct xgs_sff_select_handle *xgs_sff_select(struct xgs_sff_handle *xsh, int phy)
{
	int rc;
	int serrno;
	struct xgs_i2c_handle *xih = NULL;
	struct xgs_sff_select_handle *xssh = NULL;
	int i;
	int length;
	uint8_t page;

	if (!xsh ||
	    phy < 0 || phy >= xsh->phy_count ||
	    !xsh->ce[phy].cache) {
		errno = EINVAL;
		goto error_exit;
	}
	xssh = calloc(1, sizeof(struct xgs_sff_select_handle));
	if (!xssh)
		goto error_exit;
	xssh->phy = phy;
	xssh->xsh = xsh;
	xssh->ce = &xsh->ce[phy];
	rc = sff_select(xssh);
	if (rc < 0)
		goto error_exit;
	if (!xssh->ce->present)
		goto exit;
	xih = xgs_i2c_open(xssh->ce->bus);
	if (!xih)
		goto error_exit;
	rc = xgs_i2c_read(xih, 0x50, 0, &xssh->ce->sff_type);
	if (rc < 0)
		goto error_exit;
	if (xssh->ce->sff_type == 0xff) {
		errno = EAGAIN;
		goto error_exit;
	}
	length = XGS_SFF_EEPROM_CACHE_SIZE;
	if (xssh->ce->sff_type == SFF_ID_SFP)
		length = 128;
	if (xssh->ce->sff_type == SFF_ID_QSFP1 ||
	    xssh->ce->sff_type == SFF_ID_QSFP2 ||
	    xssh->ce->sff_type == SFF_ID_QSFP28) {
		/* Set the page register to 0 if it's not already
		 * 0. Do not always write this address as for most
		 * DACs/loopbacks it's not supported as a writable
		 * register.
		 */
		rc = xgs_i2c_read(xih, 0x50, 127, &page);
		if (rc < 0)
			goto error_exit;
		if (page) {
			rc = xgs_i2c_write(xih, 0x50, 127, 0);
			if (rc < 0)
				goto error_exit;
		}
	}
	xssh->ce->cache[0] = xssh->ce->sff_type;
	for (i = 1; i < length; i++) {
		rc = xgs_i2c_read(xih, 0x50, i, &xssh->ce->cache[i]);
		if (rc < 0)
			goto error_exit;
	}
	xgs_i2c_close(xih);
	xih = NULL;
	cpy_vendor_info(xssh);
	goto exit;

error_exit:
	serrno = errno;
	if (xih)
		xgs_i2c_close(xih);
	xgs_sff_select_close(xssh);
	xssh = NULL;
	errno = serrno;
exit:
	return xssh;
}

struct xgs_sff_select_handle *xgs_sff_select_open(struct xgs_sff_handle *xsh, int phy)
{
	int serrno;
	struct xgs_sff_select_handle *xssh = NULL;

	if (!xsh ||
	    phy < 0 || phy >= xsh->phy_count ||
	    !xsh->ce[phy].cache) {
		errno = EINVAL;
		goto error_exit;
	}
	xssh = calloc(1, sizeof(struct xgs_sff_select_handle));
	if (!xssh)
		goto error_exit;
	xssh->phy = phy;
	xssh->xsh = xsh;
	xssh->ce = &xsh->ce[phy];
	cpy_vendor_info(xssh);
	goto exit;

error_exit:
	serrno = errno;
	xgs_sff_select_close(xssh);
	xssh = NULL;
	errno = serrno;
exit:
	return xssh;
}

int xgs_sff_verify_checkcode(struct xgs_sff_select_handle *xssh)
{
	int rc = 0;

	if (xssh->ce->sff_type != SFF_ID_SFP && xssh->ce->sff_type != SFF_ID_QSFP1 &&
	    xssh->ce->sff_type != SFF_ID_QSFP2 && xssh->ce->sff_type != SFF_ID_QSFP28) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (xssh->ce->sff_type == SFF_ID_SFP) {
		rc = verify_sff_checkcode(xssh, SFF_8431_CC_BASE_START,
					  1 + SFF_8431_CC_BASE_END -
					  SFF_8431_CC_BASE_START,
					  xssh->ce->cache[SFF_8431_CC_BASE]);
		if (rc < 1)
			goto exit;
		rc = verify_sff_checkcode(xssh, SFF_8431_CC_EXT_START,
					  1 + SFF_8431_CC_EXT_END -
					  SFF_8431_CC_EXT_START,
					  xssh->ce->cache[SFF_8431_CC_EXT]);
		if (rc < 1)
			goto exit;
		goto exit;
	}
	rc = verify_sff_checkcode(xssh, SFF_8436_CC_BASE_START,
				  1 + SFF_8436_CC_BASE_END -
				  SFF_8436_CC_BASE_START,
				  xssh->ce->cache[SFF_8436_CC_BASE]);
	if (rc < 1)
		goto exit;
	rc = verify_sff_checkcode(xssh, SFF_8436_CC_EXT_START,
				  1 + SFF_8436_CC_EXT_END -
				  SFF_8436_CC_EXT_START,
				  xssh->ce->cache[SFF_8436_CC_EXT]);

exit:
	return rc;
}

int xgs_sff_present(struct xgs_sff_select_handle *xssh, int *present)
{
	int rc = 0;

	if (!xssh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!present) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (*present < 0) {
		rc = sff_present(xssh);
		if (rc < 0)
			goto exit;
	}
	*present = xssh->ce->present;
exit:
	return rc;
}

int xgs_sff_tx_fault(struct xgs_sff_select_handle *xssh, int *value)
{
	int rc = 0;

	rc = pin_get(xssh->xsh->xch, &xssh->ce->pc_tx_fault, value);
	return rc;
}

int xgs_sff_rx_los(struct xgs_sff_select_handle *xssh, int *value)
{
	int rc = 0;

	rc = pin_get(xssh->xsh->xch, &xssh->ce->pc_los, value);
	return rc;
}

int xgs_sff_tx_disable(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;

	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_tx_disable, value);
	return rc;
}

int xgs_sff_rate_select_1(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;

	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_rate_select_1, value);
	return rc;
}

int xgs_sff_rate_select_0(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;
#ifndef __x86_64__
	int index = 0;

	if (!value)
		index = 2;
#endif
	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_rate_select_0, value);
	if (rc < 0)
		goto exit;
#ifndef __x86_64__
	rc = xgs_sff_set_sff_rd(xssh->phy, index, 1);
#endif
	rc = 0;
exit:
	return rc;
}

int xgs_sff_lp_mode(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;

	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_lp_mode, value);
	return rc;
}

int xgs_sff_reset(struct xgs_sff_select_handle *xssh, int value)
{
	int rc = 0;

	rc = pin_set(xssh->xsh->xch, &xssh->ce->pc_reset, value);
	return rc;
}

int xgs_sff_irq(struct xgs_sff_select_handle *xssh, int *value)
{
	int rc = 0;

	rc = pin_get(xssh->xsh->xch, &xssh->ce->pc_irq, value);
	return rc;
}

const char *xgs_sff_get_vendor_name(struct xgs_sff_select_handle *xssh)
{
	if (!xssh)
		return NULL;
	return xssh->vendor_name;
}

const char *xgs_sff_get_vendor_pn(struct xgs_sff_select_handle *xssh)
{
	if (!xssh)
		return NULL;
	return xssh->vendor_pn;
}

const char *xgs_sff_get_vendor_sn(struct xgs_sff_select_handle *xssh)
{
	if (!xssh)
		return NULL;
	return xssh->vendor_sn;
}

int xgs_sff_event_next(struct xgs_sff_handle *xsh, int phy)
{
	int rc = 0;

	if (!xsh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (xsh->last_cpld_name == xsh->ce[phy].pc_present.cpld_name)
		goto exit;
	if (xsh->last_cpld_name) {
		rc = xgs_cpld_set_mode(xsh->xch, xsh->last_cpld_name, 0);
		if (rc < 0)
			goto exit;
	}
	xsh->last_cpld_name = xsh->ce[phy].pc_present.cpld_name;
	rc = xgs_cpld_set_mode(xsh->xch, xsh->last_cpld_name, 1);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

int xgs_sff_event_end(struct xgs_sff_handle *xsh)
{
	int rc = 0;

	if (!xsh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!xsh->last_cpld_name)
		goto exit;
	rc = xgs_cpld_set_mode(xsh->xch, xsh->last_cpld_name, 0);
	xsh->last_cpld_name = 0;
exit:
	return rc;
}

int xgs_sff_get_present_p(struct xgs_sff_handle *xsh, int phy, int **present_p)
{
	int rc = 0;

	if (!xsh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!present_p) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*present_p = &xsh->ce[phy].present;
exit:
	return rc;
}

int xgs_sff_get_cache_p(struct xgs_sff_handle *xsh, int phy, uint8_t **cache_p)
{
	int rc = 0;

	if (!xsh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (phy < 0 || phy >= xsh->phy_count) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!cache_p) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*cache_p = xsh->ce[phy].cache;
exit:
	return rc;
}

static int get_phymod_phys(struct xgs_sff_event_handle *xseh, struct xgs_plt_handle *xph, int cpld_name)
{
	int rc = 0;
	int p;
	int i;
	char key[128];
	int phy_count;
	int next_phy = 0;
	const char *mod;

	i = 1;
	if (cpld_name != 'A')
		i = 2;
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		rc = -1;
		goto exit;
	}
	xseh->rd[i].mask &= (1 << xseh->rd[i].shift) - 1;
	for (p = 0; p < phy_count; p++) {
		while (!((1 << next_phy) & xseh->rd[i].mask) && next_phy < xseh->rd[i].shift) {
			xseh->rd[i].phys[next_phy] = -1;
			next_phy++;
		}
		if (next_phy >= 16)
			continue;
		if (next_phy >= xseh->rd[i].shift)
			continue;
		snprintf(key, sizeof(key), "phy%d.mod", p);
		mod = xgs_plt_me_get(xph, key);
		if (!mod)
			continue;
		if (mod[0] != cpld_name)
			continue;
		xseh->rd[i].phys[next_phy] = p;
		next_phy++;
	}
	while (next_phy > 0 && xseh->rd[i].phys[next_phy - 1] < 0)
		next_phy--;
	xseh->rd[i].used = next_phy;
exit:
	return rc;
}

static int get_gpio_lines(struct xgs_sff_event_handle *xseh, struct xgs_plt_handle *xph)
{
	int rc = 0;
	char key[128];
	int i;
	const char *entry;

	for (i = 0; i < xseh->rd[0].used; i++) {
		snprintf(key, sizeof(key), "phy%d.pin.present", xseh->rd[0].phys[i]);
		entry = xgs_plt_me_get(xph, key);
		if (!entry) {
			rc = -1;
			goto exit;
		}
		rc = pin_entry_decode(entry, &xseh->entries[i]);
		if (rc < 0)
			goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int parse_event_line(struct xgs_sff_event_handle *xseh, struct xgs_plt_handle *xph, int cpld_name)
{
	int rc = 0;
	int count;
	int i;
	char rcn;
	char key[128];
	const char *se;

	i = 0;
	if (cpld_name == 'A')
		i = 1;
	else if (cpld_name == 'B')
		i = 2;
	xseh->rd[i].cpld_name = cpld_name;

	snprintf(key, sizeof(key), "sff.event");
	if (cpld_name)
		snprintf(key, sizeof(key), "sff.event%c", cpld_name);
	se = xgs_plt_me_get(xph, key);
	if (!se && cpld_name) {
		rc = 0;
		goto exit;
	}
	if (!se) {
		rc = 0;
		goto exit;
	}
	count = sscanf(se, "cpld:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i:%i",
		       &xseh->rd[i].reg, &xseh->rd[i].shift, &xseh->rd[i].used,
		       &xseh->rd[i].phys[0], &xseh->rd[i].phys[1], &xseh->rd[i].phys[2], &xseh->rd[i].phys[3],
		       &xseh->rd[i].phys[4], &xseh->rd[i].phys[5], &xseh->rd[i].phys[6], &xseh->rd[i].phys[7],
		       &xseh->rd[i].phys[8], &xseh->rd[i].phys[9], &xseh->rd[i].phys[10], &xseh->rd[i].phys[11],
		       &xseh->rd[i].phys[12], &xseh->rd[i].phys[13], &xseh->rd[i].phys[14], &xseh->rd[i].phys[15]);
	if (count > 3) {
		if (count == (xseh->rd[i].used + 3)) {
			rc = 0;
			goto exit;
		}
		rc = -1;
		goto exit;
	}
	count = sscanf(se, "cpld%c:%i:%i:%i", &rcn, &xseh->rd[i].reg, &xseh->rd[i].shift, &xseh->rd[i].mask);
	if (count == 4) {
		if (rcn == cpld_name) {
			rc = get_phymod_phys(xseh, xph, cpld_name);
			goto exit;
		}
		rc = -1;
		goto exit;
	}
	count = sscanf(se, "phys:%i:%i:%i", &xseh->rd[i].used, &xseh->rd[i].phys[0], &xseh->rd[i].phys[1]);
	if (count > 1) {
		if (count == (xseh->rd[i].used + 1)) {
			xseh->rd[i].reg = -1;
			xseh->rd[i].shift = -1;
			rc = get_gpio_lines(xseh, xph);
			if (rc < 0)
				goto exit;
			rc = 0;
			goto exit;
		}
		rc = -1;
		goto exit;
	}
	rc = -1;

exit:
	return rc;
}

struct xgs_sff_event_handle *xgs_sff_start_event_monitoring(void)
{
	int rc = 0;
	int i;
	int serrno;
	struct xgs_sff_event_handle *xseh = NULL;
	struct xgs_plt_handle *xph = NULL;

	xseh = calloc(1, sizeof(struct xgs_sff_event_handle));
	if (!xseh)
		goto error_exit;
	for (i = 0; i < 3; i++) {
		xseh->rd[i].reg = -1;
		xseh->rd[i].shift = -1;
	}
	xseh->sem_event = open(SFFEVENT_RESOURCE, O_RDWR | O_CREAT, S_IRUSR | S_IWUSR);
	if (xseh->sem_event < 0)
		goto error_exit;
	rc = flock(xseh->sem_event, LOCK_EX | LOCK_NB);
	if (rc < 0)
		goto error_exit;
	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;
	rc = parse_event_line(xseh, xph, 0);
	if (rc < 0)
		goto error_exit;
	rc = parse_event_line(xseh, xph, 'A');
	if (rc < 0)
		goto error_exit;
	rc = parse_event_line(xseh, xph, 'B');
	if (rc < 0)
		goto error_exit;
	if (xseh->rd[0].reg > -1) {
		xseh->xch = xgs_cpld_open();
		if (!xseh->xch)
			goto error_exit;
	}
	goto exit;

error_exit:
	serrno = errno;
	if (xseh) {
		if (xseh->sem_event >= 0) {
			flock(xseh->sem_event, LOCK_UN);
			close(xseh->sem_event);
		}
		if (xseh->xch)
			xgs_cpld_close(xseh->xch);
		free(xseh);
		xseh = NULL;
		if (xph)
			xgs_plt_close(xph);
		errno = serrno;
	}
exit:
	return xseh;
}

void xgs_sff_stop_event_monitoring(struct xgs_sff_event_handle *xseh)
{
	if (xseh) {
		if (xseh->sem_event >= 0) {
			flock(xseh->sem_event, LOCK_UN);
			close(xseh->sem_event);
		}
		if (xseh->xch)
			xgs_cpld_close(xseh->xch);
		free(xseh);
	}
}

static int read_cpld_events(struct xgs_sff_event_handle *xseh, int rd, uint32_t *events, uint32_t *presence)
{
	int rc = 0;
	uint32_t ev_reg;
	uint32_t mask;

	mask = (1 << xseh->rd[rd].used) - 1;
	rc = xgs_cpld_read(xseh->xch, xseh->rd[rd].cpld_name, xseh->rd[rd].reg, &ev_reg);
	if (rc < 0)
		goto exit;
	*events |= (ev_reg >> xseh->rd[rd].shift) & mask;
	*presence |= ev_reg & mask;
	rc = 0;
exit:
	return rc;
}

static int read_gpio_events(struct xgs_sff_event_handle *xseh, uint32_t *events, uint32_t *presence)
{
	int rc = 0;
	int val;
	int i;

	for (i = 0; i < xseh->rd[0].used; i++) {
		rc = pin_get_gpio(&xseh->entries[i], &val);
		if (rc < 0)
			goto exit;
		*presence |= (val & 1) << i;
	}
	*events = *presence ^ xseh->gpio_last_state;
	xseh->gpio_last_state = *presence;
	rc = 0;
exit:
	return rc;
}

int xgs_sff_read_events(struct xgs_sff_event_handle *xseh, int rd, uint32_t *events, uint32_t *presence, int *count, int **phys)
{
	int rc = 0;

	if (!xseh || !events || !presence) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	*events = 0;
	*presence = 0;
	*count = 0;
	if (xseh->rd[rd].used < 1)
		goto exit;
	*count = xseh->rd[rd].used;
	*phys = xseh->rd[rd].phys;
	if (xseh->rd[rd].reg > -1) {
		rc = read_cpld_events(xseh, rd, events, presence);
		goto exit;
	}
	if (rd > 0) {
		errno = EINVAL;
		rc = -1;
		goto exit;
	}
	rc = read_gpio_events(xseh, events, presence);
exit:
	return rc;
}

int xgs_sff_write_cache_file(int phy, int present, uint8_t *cache)
{
	int rc = 0;
	char filename[128];
	int fd = -1;
	int lock = LOCK_EX;
	int flags = O_RDWR | O_CREAT;
	char presentc = present & 1;
	ssize_t size;

	if (phy < 0) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!cache) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	snprintf(filename, sizeof(filename), "/tmp/sff/%d", phy);
	fd = open(filename, flags, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (fd < 0) {
		rc = -1;
		goto exit;
	}
	if (flock(fd, lock) == -1) {
		rc = -1;
		goto exit;
	}
	size = write(fd, &presentc, 1);
	if (size != 1) {
		rc = -1;
		goto exit;
	}
	size = write(fd, cache, XGS_SFF_EEPROM_CACHE_SIZE);
	if (size != XGS_SFF_EEPROM_CACHE_SIZE) {
		rc = -1;
		goto exit;
	}
exit:
	if (fd > -1)
		close(fd);
	return rc;
}

int xgs_sff_read_cache_file(int phy, int *present, uint8_t *cache)
{
	int rc = 0;
	char filename[128];
	int fd = -1;
	int lock = LOCK_SH;
	int flags = O_RDWR;
	char presentc;
	ssize_t size;

	if (phy < 0) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!present) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!cache) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	snprintf(filename, sizeof(filename), "/tmp/sff/%d", phy);
	fd = open(filename, flags, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
	if (fd < 0) {
		rc = -1;
		goto exit;
	}
	if (flock(fd, lock) == -1) {
		rc = -1;
		goto exit;
	}
	size = read(fd, &presentc, 1);
	if (size != 1) {
		rc = -1;
		goto exit;
	}
	*present = presentc;
	size = read(fd, cache, XGS_SFF_EEPROM_CACHE_SIZE);
	if (size != XGS_SFF_EEPROM_CACHE_SIZE) {
		rc = -1;
		goto exit;
	}
exit:
	if (fd > -1)
		close(fd);
	return rc;
}

const char *xgs_sff_25g_defaults(int phy, const char *label, int present, uint8_t *cache)
{
	const char *ret = NULL;
	int dac = 0;
	int dac_n = 0;
	int dac_l = 0;
	int optic = 0;
	int timbercon = 0;
	static char buffer[128];

	if (!label) {
		errno = EINVAL;
		goto exit;
	}
	if (!cache) {
		errno = EINVAL;
		goto exit;
	}

	memset(buffer, 0, sizeof(buffer));

	ret = buffer;
	if (!present) {
		optic = 1;
	} else if (cache[0] == 0x3) {
		/* SFP/SFP+/SFP28 */
		if (!strncmp((const char *)&cache[20], "TIMBERCON", 9)) {
			timbercon = 1;
			dac = 1;
		}
		if (cache[2] == 33)
			dac = 1;
		if (cache[36] == 11 || cache[36] == 12) {
			dac = 1;
			dac_l = 1;
		}
		if (cache[36] == 13) {
			dac = 1;
			dac_n = 1;
		}
		if (cache[8] & BIT(2))
			dac = 1;
		if (cache[2] == 7)
			optic = 1;
		if (cache[36] == 1 || cache[36] == 2 || cache[36] == 3 || cache[36] == 4)
			optic = 1;
		if (cache[3] & 0xf0)
			optic = 1;
		if (cache[6] & 0x0b)
			optic = 1;
		if (cache[6] & 0x04)
			dac = 1;
	} else if (cache[0] == 0x0c || cache[0] == 0x0d || cache[0] == 0x11) {
		/* QSFP/QSFP28 */
		if (!strncmp((const char *)&cache[148], "TIMBERCON", 9)) {
			timbercon = 1;
			dac = 1;
		}
		if (cache[130] == 33)
			dac = 1;
		if (cache[192] == 11 || cache[192] == 12) {
			dac = 1;
			dac_l = 1;
		}
		if (cache[192] == 13) {
			dac = 1;
			dac_n = 1;
		}
		if (cache[131] & 0x08)
			dac = 1;
		if (cache[134] & 0x04)
			dac = 1;
		if (cache[130] == 7)
			optic = 1;
		if (cache[192] == 1 || cache[192] == 2 || cache[192] == 3 || cache[192] == 4 || cache[192] == 7)
			optic = 1;
		if (cache[131] & 0x77)
			optic = 1;
		if (cache[134] & 0x03)
			optic = 1;
	} else {
		/* unknown type */
		optic = 1;
	}
	if (!optic && !dac)
		optic = 1;
	if (dac_l && dac_n)
		dac_n = 0;
	if (optic || timbercon)
		snprintf(buffer, sizeof(buffer), "port %s phy%d 25G default aneg=off FEC=off", label, phy);
	else if (dac_n)
		snprintf(buffer, sizeof(buffer), "port %s phy%d 25G default aneg=on FEC=off", label, phy);
	else if (dac)
		snprintf(buffer, sizeof(buffer), "port %s phy%d 25G default aneg=on FEC=rs", label, phy);
exit:
	return ret;
}

int xgs_sff_db_type(struct xgs_sff_select_handle *xssh, int *type)
{
	int rc = 0;

	if (!xssh) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (!type) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	*type = xssh->ce->db_sff_type;
exit:
	return rc;
}

int xgs_sff_init_pins(struct xgs_sff_handle *xsh, int phy, int speed)
{
	int rc = 0;
	int present = 0;
	int sps = 0;
	struct xgs_sff_select_handle *xssh = NULL;

	if (speed == 10000)
		sps = 1;
	xssh = xgs_sff_select(xsh, phy);
	if (!xsh) {
		rc = -1;
		goto exit;
	}
	rc = xgs_sff_present(xssh, &present);
	if (rc < 0)
		goto exit;
	rc = xgs_sff_tx_disable(xssh, 0);
	if (rc < 0 && errno != ENOTSUP)
		goto exit;
	rc = xgs_sff_rate_select_1(xssh, 1);
	if (rc < 0 && errno != ENOTSUP)
		goto exit;
	rc = xgs_sff_rate_select_0(xssh, sps);
	if (rc < 0 && errno != ENOTSUP)
		goto exit;
	rc = xgs_sff_lp_mode(xssh, 0);
	if (rc < 0 && errno != ENOTSUP)
		goto exit;
	rc = 0;
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
	return rc;
}
