/*
 * Copyright 2019 Sophos
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <getopt.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#include "xgs_platform.h"
#include "xgs_sff.h"
#include "xgs_i2c.h"

#define SFF_ID_SFP              (3)

#define BIT(bit) (1 << (bit))
#define SET_TX_DISABLE    BIT(0)
#define SET_RATE_SELECT_0 BIT(1)
#define SET_RATE_SELECT_1 BIT(2)
#define SET_LP_MODE       BIT(3)
#define SET_RESET         BIT(4)

void usage(const char *program)
{
	printf("Usage %s\n"
	       "\n"
	       "  -p n         Work on only phyn.\n"
	       "  -i           Do pin initilisation.\n"
	       "  -d n         Set tx_disable to n.\n"
	       "  -0 n         Set rate_select_0 to n.\n"
	       "  -1 n         Set rate_select_1 to n.\n"
	       "  -l n         Set lp_mode to n.\n"
	       "  -r n         Set reset to n.\n"
	       "  -f           Force dump diagnostics.\n"
	       "  -g           Dump diagnostics info if available.\n"
	       "  -t           Do test with SFP DVT board.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

static int print_sff_info(struct xgs_sff_handle *xsh, struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int present = 0;
	struct xgs_sff_select_handle *xssh = NULL;
	int tx_fault;
	int rx_los;
	int irq;

	xssh = xgs_sff_select(xsh, phy);
	if (!xsh) {
		fprintf(stderr, "Error opening sff for phy%d\n", phy);
		fprintf(stderr, "Is phy%d an SFP or QSFP?\n", phy);
		rc = -1;
		goto exit;
	}
	rc = xgs_sff_present(xssh, &present);
	if (rc < 0) {
		fprintf(stderr, "Error detecting presence of sff for phy%d\n", phy);
		goto exit;
	}
	if (!present) {
		printf("phy%d \"%s\" SFF module not present\n", phy, xgs_plt_find_label_from_phy(xph, phy));
		goto exit;
	}
	rc = xgs_sff_irq(xssh, &irq);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			irq = -1;
		} else {
			fprintf(stderr, "Error with irq pin call for phy%d\n", phy);
			goto exit;
		}
	}
	rc = xgs_sff_tx_fault(xssh, &tx_fault);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			tx_fault = -1;
		} else {
			fprintf(stderr, "Error with tx_fault pin call for phy%d\n", phy);
			goto exit;
		}
	}
	rc = xgs_sff_rx_los(xssh, &rx_los);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			rx_los = -1;
		} else {
			fprintf(stderr, "Error with rx_los pin call for phy%d\n", phy);
			goto exit;
		}
	}
	printf("phy%d \"%s\" %s %s %s ", phy, xgs_plt_find_label_from_phy(xph, phy),
	       xgs_sff_get_vendor_name(xssh), xgs_sff_get_vendor_pn(xssh), xgs_sff_get_vendor_sn(xssh));
	if (rx_los > -1)
		printf("rx_los=%d ", rx_los);
	if (tx_fault > -1)
		printf("tx_fault=%d ", tx_fault);
	if (irq > -1)
		printf("irq=%d ", irq);
	rc = xgs_sff_verify_checkcode(xssh);
	if (rc < 0) {
		fprintf(stderr, "\nError verifying SFF checkcode for phy%d\n", phy);
		printf("Checkcode failed\n");
		goto exit;
	}
	if (rc)
		printf("Checkcode passed\n");
	else
		printf("Checkcode failed\n");
	rc = 0;
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
	return rc;
}

static int print_all_sff_info(struct xgs_sff_handle *xsh, struct xgs_plt_handle *xph)
{
	int rc = 0;
	const char *me;
	int phy_count;
	int p;
	int sff;
	char key[128];

	me = xgs_plt_get_me(xph);
	phy_count = xgs_plt_get_phy_count(xph);
	if (phy_count < 0) {
		fprintf(stderr, "Error getting phy_count. %s.\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.sff", me, p);
		rc = xgs_plt_get_int(xph, key, &sff);
		if (rc >= 0 && (sff == 8431 || sff == 8436)) {
			rc = print_sff_info(xsh, xph, p);
			if (rc < 0)
				fprintf(stderr, "Error with sff phy%d %s\n", p, strerror(errno));
		}
	}
	rc = 0;
exit:
	return rc;
}

static int set_sff_pins(struct xgs_sff_handle *xsh, int phy, int mask, int set)
{
	int rc = 0;
	int present = 0;
	int val;
	struct xgs_sff_select_handle *xssh = NULL;

	xssh = xgs_sff_select(xsh, phy);
	if (!xssh) {
		fprintf(stderr, "Error selecting sff for phy%d\n", phy);
		fprintf(stderr, "Is phy%d an SFP or QSFP?\n", phy);
		rc = -1;
		goto exit;
	}
	rc = xgs_sff_present(xssh, &present);
	if (rc < 0) {
		fprintf(stderr, "Error detecting presence of sff for phy%d\n", phy);
		goto exit;
	}
	if (!present)
		printf("SFF module not present on phy%d\n", phy);
	if (mask & SET_TX_DISABLE) {
		val = 0;
		if (set & SET_TX_DISABLE)
			val = 1;
		rc = xgs_sff_tx_disable(xssh, val);
		if (rc < 0) {
			if (errno == ENOTSUP) {
				fprintf(stderr, "tx_disable not supported for phy%d\n", phy);
			} else {
				fprintf(stderr, "Error setting tx_disable for phy%d\n", phy);
				goto exit;
			}
		}
	}
	if (mask & SET_RATE_SELECT_1) {
		val = 0;
		if (set & SET_RATE_SELECT_1)
			val = 1;
		rc = xgs_sff_rate_select_1(xssh, val);
		if (rc < 0) {
			if (errno == ENOTSUP) {
				fprintf(stderr, "rate_select_1 not supported for phy%d\n", phy);
			} else {
				fprintf(stderr, "Error setting sff_rate_select_1 for phy%d\n", phy);
				goto exit;
			}
		}
	}
	if (mask & SET_RATE_SELECT_0) {
		val = 0;
		if (set & SET_RATE_SELECT_0)
			val = 1;
		rc = xgs_sff_rate_select_0(xssh, val);
		if (rc < 0) {
			if (errno == ENOTSUP) {
				fprintf(stderr, "rate_select_0 not supported for phy%d\n", phy);
			} else {
				fprintf(stderr, "Error setting sff_rate_select_0 for phy%d\n", phy);
				goto exit;
			}
		}
	}
	if (mask & SET_LP_MODE) {
		val = 0;
		if (set & SET_LP_MODE)
			val = 1;
		rc = xgs_sff_lp_mode(xssh, val);
		if (rc < 0) {
			if (errno == ENOTSUP) {
				fprintf(stderr, "lp_mode not supported for phy%d\n", phy);
			} else {
				fprintf(stderr, "Error setting lp_mode for phy%d\n", phy);
				goto exit;
			}
		}
	}
	if (mask & SET_RESET) {
		val = 0;
		if (set & SET_RESET)
			val = 1;
		rc = xgs_sff_reset(xssh, val);
		if (rc < 0) {
			if (errno == ENOTSUP) {
				fprintf(stderr, "reset not supported for phy%d\n", phy);
			} else {
				fprintf(stderr, "Error setting reset for phy%d\n", phy);
				goto exit;
			}
		}
	}
	rc = 0;
exit:
	if (xssh)
		xgs_sff_select_close(xssh);
	return rc;
}

struct xgs_sff_dvtb_handle {
	struct xgs_i2c_handle *xih;
	int phy;
};

#define DVTP_BUS_ADDR   (0x38)
#define DVTP_TX_FAULT   0
#define DVTP_AS0        5
#define DVTP_AS1        2
#define DVTP_RX_LOS     4
#define DVTP_TX_DISABLE 1
#define DVTP_PRESENT    3

static int dvt_board_set_pin(struct xgs_sff_dvtb_handle *xfdbh, int pin, int val)
{
	int rc = 0;
	uint8_t data;

	rc = xgs_i2c_read(xfdbh->xih, DVTP_BUS_ADDR, 1, &data);
	if (rc < 0)
		goto exit;
	data &= ~(1 << pin);
	data |= (val & 1) << pin;
	rc = xgs_i2c_write(xfdbh->xih, DVTP_BUS_ADDR, 1, data);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int dvt_board_get_pin(struct xgs_sff_dvtb_handle *xfdbh, int pin, int *val)
{
	int rc = 0;
	uint8_t data;

	rc = xgs_i2c_read(xfdbh->xih, DVTP_BUS_ADDR, 0, &data);
	if (rc < 0)
		goto exit;
	*val = (data >> pin) & 1;
	rc = 0;
exit:
	return rc;
}

static int dvt_board_init(struct xgs_sff_dvtb_handle *xfdbh)
{
	int rc = 0;

	/* don't invert any pins */
	rc = xgs_i2c_write(xfdbh->xih, DVTP_BUS_ADDR, 2, 0);
	if (rc < 0)
		goto exit;
	/* Set the input and output pins */
	rc = xgs_i2c_write(xfdbh->xih, DVTP_BUS_ADDR, 3, 0xe6);
	if (rc < 0)
		goto exit;
	rc = xgs_i2c_write(xfdbh->xih, DVTP_BUS_ADDR, 1, 0xff);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}

static int dvt_board_set_present(struct xgs_sff_dvtb_handle *xfdbh, int val)
{
	return dvt_board_set_pin(xfdbh, DVTP_PRESENT, val);
}

static int dvt_board_set_tx_fault(struct xgs_sff_dvtb_handle *xfdbh, int val)
{
	return dvt_board_set_pin(xfdbh, DVTP_TX_FAULT, val);
}

static int dvt_board_set_rx_los(struct xgs_sff_dvtb_handle *xfdbh, int val)
{
	return dvt_board_set_pin(xfdbh, DVTP_RX_LOS, val);
}

static int dvt_board_get_as0(struct xgs_sff_dvtb_handle *xfdbh, int *val)
{
	return dvt_board_get_pin(xfdbh, DVTP_AS0, val);
}

static int dvt_board_get_as1(struct xgs_sff_dvtb_handle *xfdbh, int *val)
{
	return dvt_board_get_pin(xfdbh, DVTP_AS1, val);
}

static int dvt_board_get_tx_disable(struct xgs_sff_dvtb_handle *xfdbh, int *val)
{
	return dvt_board_get_pin(xfdbh, DVTP_TX_DISABLE, val);
}

struct xgs_sff_dvtb_handle *open_dvtb(int phy)
{
	int rc;
	int bus;
	int addr;
	int count;
	char key[128];
	const char *sff;
	struct xgs_sff_dvtb_handle *xfdbh = NULL;
	struct xgs_plt_handle *xph = NULL;

	xfdbh = calloc(1, sizeof(struct xgs_sff_dvtb_handle));
	if (!xfdbh)
		goto error_exit;
	xfdbh->phy = phy;
	xph = xgs_plt_open(O_RDONLY);
	if (!xph)
		goto error_exit;
	snprintf(key, sizeof(key), "phy%d.SFF-8431", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff)
		goto error_exit;
	count = sscanf(sff, "i2c1:%i:%i", &bus, &addr);
	if (count != 2)
		goto error_exit;
	xfdbh->xih = xgs_i2c_open(bus);
	if (!xfdbh->xih)
		goto error_exit;
	rc = dvt_board_init(xfdbh);
	if (rc < 0)
		goto error_exit;
	goto exit;
error_exit:
	if (xfdbh) {
		if (xfdbh->xih)
			xgs_i2c_close(xfdbh->xih);
		free(xfdbh);
		xfdbh = NULL;
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	return xfdbh;
}

void close_dvtb(struct xgs_sff_dvtb_handle *xfdbh)
{
	if (xfdbh) {
		if (xfdbh->xih)
			xgs_i2c_close(xfdbh->xih);
		free(xfdbh);
	}
}

static int sfp_dvt_board_test(struct xgs_plt_handle *xph, int phy)
{
	int rc = 0;
	int val = 0;
	int test_error;
	int any_test_error = 0;
	struct xgs_sff_dvtb_handle *xfdbh = NULL;
	struct xgs_sff_handle *xsh = NULL;
	struct xgs_sff_select_handle *xssh = NULL;
	char key[128];
	const char *as0_pd;
	const char *as1_pd;
	const char *type;

	xfdbh = open_dvtb(phy);
	if (!xfdbh) {
		fprintf(stderr, "Error opening the SFP DVT test board for phy%d %s\n", phy, strerror(errno));
		rc = -1;
		goto exit;
	}
	xsh = xgs_sff_open();
	if (!xsh) {
		fprintf(stderr, "Error opening sff for phy%d\n", phy);
		rc = -1;
		goto exit;
	}
	xssh = xgs_sff_select(xsh, phy);
	if (!xsh) {
		fprintf(stderr, "Error opening sff for phy%d\n", phy);
		fprintf(stderr, "Is phy%d an SFP or QSFP?\n", phy);
		rc = -1;
		goto exit;
	}

	/* present pin test */
	test_error = 0;
	printf("Testing present pin for phy%d\n", phy);
	rc = xgs_sff_present(xssh, &val);
	if (rc < 0) {
		fprintf(stderr, "Error detecting presence of sfp for phy%d\n", phy);
		goto exit;
	}
	if (val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting present when present not set on phy%d\n", phy);
	}
	rc = dvt_board_set_present(xfdbh, 0);
	if (rc < 0) {
		fprintf(stderr, "Error setting present pin of sfp for phy%d\n", phy);
		goto exit;
	}
	val = -1;
	rc = xgs_sff_present(xssh, &val);
	if (rc < 0) {
		fprintf(stderr, "Error detecting presence of sfp for phy%d\n", phy);
		goto exit;
	}
	if (!val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting not present when present is set on phy%d\n", phy);
	}
	printf("Done testing present pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	/* tx_fault pin test */
	test_error = 0;
	printf("Testing tx_fault pin for phy%d\n", phy);
	rc = dvt_board_set_tx_fault(xfdbh, 0);
	if (rc < 0) {
		fprintf(stderr, "Error setting tx_fault pin of sfp for phy%d\n", phy);
		goto exit;
	}
	rc = xgs_sff_tx_fault(xssh, &val);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			val = 0;
			fprintf(stderr, "Pin tx_fault not supported for phy%d\n", phy);
		} else {
			fprintf(stderr, "Error detecting tx_fault of sfp for phy%d\n", phy);
			goto exit;
		}
	}
	if (val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting tx_fault when tx_fault not set on phy%d\n", phy);
	}
	rc = dvt_board_set_tx_fault(xfdbh, 1);
	if (rc < 0) {
		fprintf(stderr, "Error setting tx_fault pin of sfp for phy%d\n", phy);
		goto exit;
	}
	rc = xgs_sff_tx_fault(xssh, &val);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			val = 1;
		} else {
			fprintf(stderr, "Error detecting tx_fault of sfp for phy%d\n", phy);
			goto exit;
		}
	}
	if (!val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting not tx_fault when tx_fault is set on phy%d\n", phy);
	}
	printf("Done testing tx_fault pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	/* rx_los pin test */
	test_error = 0;
	printf("Testing rx_los pin for phy%d\n", phy);
	rc = dvt_board_set_rx_los(xfdbh, 0);
	if (rc < 0) {
		fprintf(stderr, "Error setting rx_los pin of sfp for phy%d\n", phy);
		goto exit;
	}
	rc = xgs_sff_rx_los(xssh, &val);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			val = 0;
			fprintf(stderr, "Pin rx_los not supported for phy%d\n", phy);
		} else {
			fprintf(stderr, "Error detecting rx_los of sfp for phy%d\n", phy);
			goto exit;
		}
	}
	if (val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting rx_los when rx_los not set on phy%d\n", phy);
	}
	rc = dvt_board_set_rx_los(xfdbh, 1);
	if (rc < 0) {
		fprintf(stderr, "Error setting rx_los pin of sfp for phy%d\n", phy);
		goto exit;
	}
	rc = xgs_sff_rx_los(xssh, &val);
	if (rc < 0) {
		if (errno == ENOTSUP) {
			val = 1;
		} else {
			fprintf(stderr, "Error detecting rx_los of sfp for phy%d\n", phy);
			goto exit;
		}
	}
	if (!val) {
		test_error = 1;
		fprintf(stderr, "SFP reporting not rx_los when rx_los is set on phy%d\n", phy);
	}
	printf("Done testing rx_los pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	snprintf(key, sizeof(key), "phy%d.pin.rate_select_0", phy);
	as0_pd = xgs_plt_me_get(xph, key);
	snprintf(key, sizeof(key), "phy%d.pin.rate_select_1", phy);
	as1_pd = xgs_plt_me_get(xph, key);
	snprintf(key, sizeof(key), "phy%d.type", phy);
	type = xgs_plt_me_get(xph, key);
	if (!type) {
		fprintf(stderr, "Error reading phy%d.type\n", phy);
		goto exit;
	}
	/* as0 pin test */
	test_error = 0;
	printf("Testing as0 pin for phy%d\n", phy);
	if (as0_pd) {
		rc = xgs_sff_rate_select_0(xssh, 1);
		if (rc < 0) {
			fprintf(stderr, "Error setting as0 (rate_select_0) of sfp for phy%d\n", phy);
			goto exit;
		}
		rc = dvt_board_get_as0(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as0 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (!val) {
			test_error = 1;
			fprintf(stderr, "TB reporting not as0 when as0 is set on phy%d\n", phy);
		}
		rc = xgs_sff_rate_select_0(xssh, 0);
		if (rc < 0) {
			fprintf(stderr, "Error setting as0 (rate_select_0) of sfp for phy%d\n", phy);
			goto exit;
		}
		rc = dvt_board_get_as0(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as0 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (val) {
			test_error = 1;
			fprintf(stderr, "TB reporting as0 when as0 is not set on phy%d\n", phy);
		}
	} else {
		if (!strcmp(type, "SFP+")) {
			fprintf(stderr, "ERROR Pin as0 not supported in platform data for SFP+ phy%d\n", phy);
			test_error = 1;
		} else {
			fprintf(stderr, "Pin as0 not supported in platform data for SFP phy%d\n", phy);
		}
		rc = dvt_board_get_as0(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as0 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		fprintf(stderr, "TB reporting as0 %d for phy%d\n", val, phy);
		if (val && !strcmp(type, "SFP")) {
			fprintf(stderr, "TB reporting as0 %d for SFP phy%d\n", val, phy);
			test_error = 1;
		}
	}
	printf("Done testing as0 pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	/* as1 pin test */
	test_error = 0;
	printf("Testing as1 pin for phy%d\n", phy);
	if (as1_pd) {
		rc = xgs_sff_rate_select_1(xssh, 1);
		if (rc < 0) {
			fprintf(stderr, "Error setting as1 (rate_select_1) of sfp for phy%d\n", phy);
			goto exit;
		}
		rc = dvt_board_get_as1(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as1 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (!val) {
			test_error = 1;
			fprintf(stderr, "TB reporting not as1 when as1 is set on phy%d\n", phy);
		}
		rc = xgs_sff_rate_select_1(xssh, 0);
		if (rc < 0) {
			fprintf(stderr, "Error setting as1 (rate_select_1) of sfp for phy%d\n", phy);
			goto exit;
		}
		rc = dvt_board_get_as1(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as1 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (val) {
			test_error = 1;
			fprintf(stderr, "TB reporting as1 when as1 is not set on phy%d\n", phy);
		}
	} else {
		fprintf(stderr, "Pin as1 not supported in platform data for phy%d\n", phy);
		rc = dvt_board_get_as1(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting as1 pin of sfp for phy%d\n", phy);
			goto exit;
		}
		fprintf(stderr, "TB reporting as1 %d for phy%d\n", val, phy);
	}
	printf("Done testing as1 pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	/* tx_disable pin test */
	test_error = 0;
	printf("Testing tx_disable pin for phy%d\n", phy);
	rc = xgs_sff_tx_disable(xssh, 1);
	if (rc < 0 && errno != ENOTSUP) {
		fprintf(stderr, "Error setting tx_disable of sfp for phy%d\n", phy);
		goto exit;
	}
	if (rc < 0 && errno == ENOTSUP) {
		fprintf(stderr, "Pin tx_disable not supported for phy%d\n", phy);
	} else {
		rc = dvt_board_get_tx_disable(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting tx_disable pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (!val) {
			test_error = 1;
			fprintf(stderr, "TB reporting not tx_disable when tx_disable is set on phy%d\n", phy);
		}
		rc = xgs_sff_tx_disable(xssh, 0);
		if (rc < 0) {
			fprintf(stderr, "Error setting tx_disable of sfp for phy%d\n", phy);
			goto exit;
		}
		rc = dvt_board_get_tx_disable(xfdbh, &val);
		if (rc < 0) {
			fprintf(stderr, "Error getting tx_disable pin of sfp for phy%d\n", phy);
			goto exit;
		}
		if (val) {
			test_error = 1;
			fprintf(stderr, "TB reporting tx_disable when tx_disable is not set on phy%d\n", phy);
		}
	}
	printf("Done testing tx_disable pin for phy%d %s\n", phy, test_error ? "FAIL" : "PASS");
	any_test_error |= test_error;

	printf("Done testing pins for phy%d %s\n", phy, any_test_error ? "FAIL" : "PASS");

exit:
	if (xssh)
		xgs_sff_select_close(xssh);
	if (xsh)
		xgs_sff_close(xsh);
	if (xfdbh)
		close_dvtb(xfdbh);
	return rc;
}

#define data_offset (96)

static int print_diag_info(int phy, int force)
{
	int rc = 0;
	int bus;
	int addr;
	int count;
	char key[128];
	const char *sff;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_i2c_handle *xih = NULL;
	uint8_t sff_type;
	uint8_t b92;
	uint8_t data[10];
	int i;
	uint16_t temperature;
	uint16_t vcc;
	uint16_t tx_bias;
	uint16_t tx_power;
	uint16_t rx_power;
	float work;

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error with xgs_plt_open\n");
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.sff", phy);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		fprintf(stderr, "Error getting %s\n", key);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.SFF-%s", phy, sff);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		fprintf(stderr, "Error getting %s\n", key);
		rc = -1;
		goto exit;
	}
	count = sscanf(sff, "i2c1:%i:%i", &bus, &addr);
	if (count != 2) {
		fprintf(stderr, "Error decoding %s\n", sff);
		rc = -1;
		goto exit;
	}
	xih = xgs_i2c_open(bus);
	if (!xih) {
		fprintf(stderr, "Error opening I2C bus %d\n", bus);
		rc = -1;
		goto exit;
	}
	rc = xgs_i2c_read(xih, addr, 0, &sff_type);
	if (rc < 0) {
		fprintf(stderr, "Error reading I2C %d 0x%2.2x %d\n", bus, addr, 0);
		goto exit;
	}
	if (sff_type == SFF_ID_SFP) {
		rc = xgs_i2c_read(xih, addr, 92, &b92);
		if (rc < 0)
			goto exit;
		if (!force) {
			if (!(b92 & BIT(6))) {
				fprintf(stderr, "Diagnostic monitoring not supported on this module\n");
				rc = -1;
				goto exit;
			}
			if (!(b92 & BIT(5))) {
				fprintf(stderr, "Internal Calibration not supported on this module\n");
				rc = -1;
				goto exit;
			}
		}
		for (i = 0; i < 10; i++) {
			rc = xgs_i2c_read(xih, addr + 1, data_offset + i, &data[i]);
			if (rc < 0)
				goto exit;
		}
		temperature = (data[0] << 8) | data[1];
		vcc = (data[2] << 8) | data[3];
		tx_bias = (data[4] << 8) | data[5];
		tx_power = (data[6] << 8) | data[7];
		rx_power = (data[8] << 8) | data[9];
		work = ((int16_t)temperature);
		work = work / 256;
		printf("Temperature (0x%4.4x) %.1f C\n", temperature, work);
		work = vcc;
		work = work / 10000;
		printf("Vcc (0x%4.4x) %.3f V\n", vcc, work);
		if (!force) {
			work = tx_bias;
			work = (work * 2) / 1000;
			printf("TX Bias (0x%4.4x) %.3f mA\n", tx_bias, work);
			work = tx_power;
			work = work / 10000;
			printf("TX Power (0x%4.4x) %.3f mW\n", tx_power, work);
			work = rx_power;
			work = work / 10000;
			printf("RX Power (0x%4.4x) %.3f mW\n", rx_power, work);
		}
	}

	rc = 0;

exit:
	if (xih)
		xgs_i2c_close(xih);
	if (xph)
		xgs_plt_close(xph);
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	struct xgs_sff_handle *xsh = NULL;
	int c;
	int longindex;
	int phy = 0;
	int phy_opt = 0;
	int init_opt = 0;
	int test_opt = 0;
	int diag_opt = 0;
	int force_diag_opt = 0;
	int set = 0;
	int mask = 0;
	int val;
	struct option options[] = {
		{ "help",          0, NULL, 'h' },
		{ "phy",           1, NULL, 'p' },
		{ "init",          0, NULL, 'i' },
		{ "tx_disable",    1, NULL, 'd' },
		{ "rate_select_0", 1, NULL, '0' },
		{ "rate_select_1", 1, NULL, '1' },
		{ "lp_mode",       1, NULL, 'l' },
		{ "reset",         1, NULL, 'r' },
		{ "test",          0, NULL, 't' },
		{ "diag",          0, NULL, 'g' },
		{ "force-temp",    0, NULL, 'f' },
	};

	while ((c = getopt_long(argc, argv, "itd:0:1:l:r:p:fgh", options, &longindex)) != -1) {
		switch (c) {
		case 'p':
			phy_opt = 1;
			phy = strtol(optarg, NULL, 0);
			break;
		case 'i':
			init_opt = 1;
			break;
		case 't':
			test_opt = 1;
			break;
		case 'f':
			force_diag_opt = 1;
			break;
		case 'g':
			diag_opt = 1;
			break;
		case 'd':
			mask |= SET_TX_DISABLE;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_TX_DISABLE;
			break;
		case '0':
			mask |= SET_RATE_SELECT_0;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_RATE_SELECT_0;
			break;
		case '1':
			mask |= SET_RATE_SELECT_1;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_RATE_SELECT_1;
			break;
		case 'l':
			mask |= SET_LP_MODE;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_LP_MODE;
			break;
		case 'r':
			mask |= SET_RESET;
			val = strtol(optarg, NULL, 0);
			if (val)
				set |= SET_RESET;
			break;
		case 'h':
			usage(argv[0]);
			goto exit;
		default:
			usage(argv[0]);
			goto error_exit;
		}
	}
	if (init_opt && !phy_opt) {
		fprintf(stderr, "Error you must specify a phy -p to do initilisation.\n");
		goto error_exit;
	}
	if (!phy_opt && mask) {
		fprintf(stderr, "Error you must specify a phy -p to do pin sets.\n");
		goto error_exit;
	}
	if (test_opt && !phy_opt) {
		fprintf(stderr, "Error you must specify a phy -p to do test.\n");
		goto error_exit;
	}
	if (diag_opt && !phy_opt) {
		fprintf(stderr, "Error you must specify a phy -p to do diag info.\n");
		goto error_exit;
	}
	if (force_diag_opt && !phy_opt) {
		fprintf(stderr, "Error you must specify a phy -p to do diag info.\n");
		goto error_exit;
	}

	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform handle. %s.\n", strerror(errno));
		goto error_exit;
	}
	if (phy_opt && test_opt) {
		rc = sfp_dvt_board_test(xph, phy);
		if (rc < 0) {
			fprintf(stderr, "Error with sfp DVT board test for phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	if (phy_opt && (diag_opt || force_diag_opt)) {
		rc = print_diag_info(phy, force_diag_opt);
		if (rc < 0) {
			fprintf(stderr, "Error with diagnostic info for phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	xsh = xgs_sff_open();
	if (!xsh) {
		fprintf(stderr, "Error opening sff handle. %s.\n", strerror(errno));
		exit(EXIT_FAILURE);
	}
	if (phy_opt && mask) {
		rc = set_sff_pins(xsh, phy, mask, set);
		if (rc < 0) {
			fprintf(stderr, "Error with sff set pins for phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	if (phy_opt && !init_opt) {
		rc = print_sff_info(xsh, xph, phy);
		if (rc < 0) {
			fprintf(stderr, "Error with sff phy%d %s\n", phy, strerror(errno));
			goto error_exit;
		}
		goto exit;
	}
	if (!phy_opt && !init_opt) {
		rc = print_all_sff_info(xsh, xph);
		if (rc < 0) {
			fprintf(stderr, "Error with sff print info %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (phy_opt && init_opt) {
		rc = xgs_sff_init_pins(xsh, phy, 10000);
		if (rc < 0)
			fprintf(stderr, "Error with sff init for phy%d %s\n", phy, strerror(errno));
		if (!rc)
			goto error_exit;
		goto exit;
	}
	goto exit;
error_exit:
	if (xph)
		xgs_plt_close(xph);
	if (xsh)
		xgs_sff_close(xsh);
	exit(EXIT_FAILURE);
exit:
	if (xph)
		xgs_plt_close(xph);
	if (xsh)
		xgs_sff_close(xsh);

	exit(EXIT_SUCCESS);
}
