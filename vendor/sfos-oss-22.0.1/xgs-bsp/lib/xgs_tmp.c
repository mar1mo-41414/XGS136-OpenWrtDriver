/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <math.h>

#include "xgs_tmp.h"
#include "xgs_mdio.h"
#include "xgs_mq.h"

#ifndef __x86_64__
static int fetch_phy_temperature_mq(int db_dev_id, int phys_id, int *temp1, int *temp2)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "phytemp %d %d",
			 db_dev_id, phys_id);
	if (count < 0) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if ((unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command(out_buffer, in_buffer, 0);
	if (rc < 0)
		goto exit;
	count = sscanf(in_buffer, "OK %i %i", temp1, temp2);
	if (count != 2) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

static int fetch_phy_temperature_6163(int bus, int dev, int port, int *temp)
{
	int rc = 0;
	struct xgs_mdio_handle *xmh = NULL;
	uint16_t value;

	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		rc = -1;
		goto exit;
	}
	rc = xgs_mdio_read_switch_phy(xmh, dev, port, 6, 28, &value);
	if (rc < 0)
		goto exit;
	value &= 0xff;
	*temp = ((int)value - 75) * 1000;
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	return rc;
}
#endif

#ifdef __x86_64__
static int fetch_phy_temperature_gpy241(int bus, int busaddr, int *temp)
{
	int rc = 0;
	struct xgs_mdio_handle *xmh = NULL;
	uint16_t data;
	double T;
	double N;

	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		rc = -1;
		goto exit;
	}
	rc = xgs_mdio_read45(xmh, busaddr, 30, 14, &data);
	if (rc < 0)
		goto exit;
	data &= 0x3ff;
	N = data;
	T = (-2.5761E-11) * (N * N * N * N) + (9.7332E-8) * (N * N * N) +
		(-1.9165E-04) * (N * N) + (3.0762E-1) * N + (-5.2156E+1);
	*temp = (int)(T * 1000);
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	return rc;
}

static int fetch_phy_temperature_mvl1543(int bus, int busaddr, int *temp)
{
	int rc = 0;
	struct xgs_mdio_handle *xmh = NULL;
	uint16_t data;
	int temperature;

	*temp = 0;
	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		rc = -1;
		goto exit;
	}
	rc = xgs_mdio_read45(xmh, busaddr, 3, 0x80da, &data);
	if (rc < 0)
		goto exit;
	data &= 0x1f;
	temperature = (int)data * 5 - 25;
	if (temperature > 0)
		*temp = temperature * 1000;
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	return rc;
}

static int fetch_phy_temperature_mvl3610(int bus, int busaddr, int *temp)
{
	int rc = 0;
	struct xgs_mdio_handle *xmh = NULL;
	uint16_t data;
	uint32_t utemp;
	int32_t stemp;

	*temp = 0;
	xmh = xgs_mdio_open(bus);
	if (!xmh) {
		rc = -1;
		goto exit;
	}
	rc = xgs_mdio_read45(xmh, busaddr, 3, 0xdb0c, &data);
	if (rc < 0)
		goto exit;
	data &= 0xfff;
	utemp = data;
	if (data & 0x800)
		utemp |= 0xfffff000;
	stemp = (int32_t)utemp;

	*temp = (stemp * 905 + 1122000) / 10;
	rc = 0;
exit:
	if (xmh)
		xgs_mdio_close(xmh);
	return rc;
}
#endif

int xgs_tmp_read_phy(struct xgs_plt_handle *xph, int phy, int *temp1, int *temp2)
{
	int rc = 0;
	int count;
	const char *me;
	const char *dbeth;
	const char *dbphy;
	const char *mdio;
	int eth;
	char key[128];
	struct xgs_plt_port port;
	int bus;
	int dev;

	*temp1 = 0;
	*temp2 = 0;
	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, phy);
	dbeth = xgs_plt_get(xph, key);
	if (!dbeth) {
		rc = -1;
		goto exit;
	}
	eth = strtol(dbeth, NULL, 0);
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, &port);
	if (rc < 0)
		goto exit;
	snprintf(key, sizeof(key), "%s.phy%d.phy", me, phy);
	dbphy = xgs_plt_get(xph, key);
	if (!dbphy) {
		rc = -1;
		goto exit;
	}
#ifndef __x86_64__
	if (!strcmp(dbphy, "MVL6193")) {
		snprintf(key, sizeof(key), "%s.device%d.mdio", me, port.device);
		mdio = xgs_plt_get(xph, key);
		if (!mdio) {
			rc = -1;
			goto exit;
		}
		count = sscanf(mdio, "mdio22:%i:%i", &bus, &dev);
		if (count != 2) {
			rc = -1;
			goto exit;
		}
		rc = fetch_phy_temperature_6163(bus, dev, port.mac_port, temp1);
		if (rc < 0)
			goto exit;
		rc = 0;
		goto exit;
	}
	rc = fetch_phy_temperature_mq(port.device, port.mac_port, temp1, temp2);
	if (rc < 0)
		goto exit;
#else
	if (!strcmp(dbphy, "GPY241")) {
		snprintf(key, sizeof(key), "%s.phy%d.GPY241", me, phy);
		mdio = xgs_plt_get(xph, key);
		if (!mdio) {
			rc = -1;
			goto exit;
		}
		count = sscanf(mdio, "mdio45:%i:%i", &bus, &dev);
		if (count != 2) {
			rc = -1;
			goto exit;
		}
		rc = fetch_phy_temperature_gpy241(bus, dev, temp1);
		if (rc < 0)
			goto exit;
		rc = 0;
		goto exit;
	}
	if (!strcmp(dbphy, "MVL1543")) {
		snprintf(key, sizeof(key), "%s.phy%d.MVL1543", me, phy);
		mdio = xgs_plt_get(xph, key);
		if (!mdio) {
			rc = -1;
			goto exit;
		}
		count = sscanf(mdio, "mdio45:%i:%i", &bus, &dev);
		if (count != 2) {
			rc = -1;
			goto exit;
		}
		rc = fetch_phy_temperature_mvl1543(bus, dev, temp1);
		if (rc < 0)
			goto exit;
		rc = 0;
		goto exit;
	}
	if (!strcmp(dbphy, "MVL3610")) {
		snprintf(key, sizeof(key), "%s.phy%d.MVL3610", me, phy);
		mdio = xgs_plt_get(xph, key);
		if (!mdio) {
			rc = -1;
			goto exit;
		}
		count = sscanf(mdio, "mdio45:%i:%i", &bus, &dev);
		if (count != 2) {
			rc = -1;
			goto exit;
		}
		rc = fetch_phy_temperature_mvl3610(bus, dev, temp1);
		if (rc < 0)
			goto exit;
		rc = 0;
		goto exit;
	}
#endif
	rc = 0;
exit:
	return rc;
}

#ifndef __x86_64__
static int fetch_cpss_temperature(int switch_id, int *temp)
{
	int rc = 0;
	int count;
	char in_buffer[XGS_NWA_MSG_BUFFER_SIZE];
	char out_buffer[XGS_NWA_MSG_BUFFER_SIZE];

	count = snprintf(out_buffer, sizeof(out_buffer), "switchtemp %d", switch_id);
	if (count < 0) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if ((unsigned int)count >= sizeof(out_buffer)) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = xgs_mq_do_nwa_command(out_buffer, in_buffer, 0);
	if (rc < 0)
		goto exit;
	count = sscanf(in_buffer, "OK %i", temp);
	if (count != 1) {
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	rc = 0;
exit:
	return rc;
}

int xgs_tmp_read_cpss(struct xgs_plt_handle *xph, int device_num, int *temp)
{
	int rc = 0;
	const char *me;
	const char *dbid;
	int switch_id;
	char key[128];

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.device%d.id", me, device_num);
	dbid = xgs_plt_get(xph, key);
	if (!dbid) {
		rc = -1;
		goto exit;
	}
	switch_id = strtol(dbid, NULL, 0);
	rc = fetch_cpss_temperature(switch_id, temp);
	if (rc < 0)
		goto exit;
	rc = 0;
exit:
	return rc;
}
#endif
