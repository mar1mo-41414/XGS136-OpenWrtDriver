/*
 * Copyright 2020 Sophos
 */

#ifndef __XGS_1US_LED_BUS_C__
#define __XGS_1US_LED_BUS_C__

/* General Defines */
#define NUMPORTS 20

/* Register Defines */
#define UART_GPIO_MUX         0x8030000004f8
#define BGX_CMR_RX_STAT0      0x87E0E0000070
#define BGX_CMR_TX_STAT4      0x87E0E0000620
#define BGX_CMR_CONFIG        0x87E0E0000000 //10:8
#define BGX_SPU_BR_STATUS1    0x87E0E0010030 // bit12
#define BGX_GMP_RX_STATES     0x87E0E0030058 // bit14:10
#define BGX_GMP_PCS_RX_SYNC   0x87E0E0030050
#define BGX_GMP_PCS_MR_STATUS 0x87E0E0030008
#define GSER_RX_EIE_DETSTS    0x87E090000150
#define CGX_CMR_CONFIG        0x87E0E0000000
#define CGX_SPU_STATUS1       0x87E0E0010008
#define CGX_SMU_RX_CTL        0x87E0E0020048
#define CGX_GMP_PCS_MR_STATUS 0x87E0E0030008
// 96XX C0 10G SERDES CDR lock bit 0
#define GSERR_LN_CDR_RXCLK_DLPF_STATUS5 0x87e0a0010620
// 96XX D0 10G SERDES CDR lock bit 4
#define GSERR_LANE_STATUS_BSTS 0x87E0A0081070

int cn96xx_d0;

struct xgs_led_state {
	struct port_status *ports;
	int uart;
	char *write_buf;
	int numports;
	int initialized;
	int rate;
	int rate_ctr;
};

struct port_status {
	int phy;
	int link;
	int speed;
	int ispeed;
	int last_ispeed;
	int tx_act;
	int rx_act;
	int bgx_num;
	int bgx_cmr;
	uint64_t link_addr_10G;
	uint64_t link_addr_10G_2;
	uint64_t link_addr_1G;
	uint64_t link_addr_1G_2;
	uint64_t cdr_lock_addr;
	uint64_t speed_addr;
	uint64_t rx_act_addr;
	uint64_t tx_act_addr;
	uint64_t rx_act_last;
	uint64_t tx_act_last;
	int cpld_reg;
	int cpld_shift;
	int used;
	int cdr_shift;
};

enum port_modes {
	MSGMII,
	MXAUI,
	MRXAUI,
	M10G_R,
	M40G,
	RSV1,
	MQSGMII,
	M25G_R,
	OTHER
};

struct port_decode {
	const char label[4];
	int port_id;
	int mode;
	int bgx;
	int lane;
	int total;
};

/* Open Serial Port Object */
int open_port(const char *dev)
{
	int fd; /* File descriptor for the port */

	fd = open(dev, O_RDWR | O_NOCTTY | O_NDELAY);
	if (fd == -1)
		fprintf(stderr, "%s: Unable to open %s\n", __func__, dev);
	else
		fcntl(fd, F_SETFL, 0);

	return fd;
}

/* Initialize serial port */
int init_serial_port(const char *dev)
{
	struct termios SerialPortSettings;      /* Create the structure  */
	int fd;

	/* Open Uart device */
	fd = open_port(dev);

	/* configure serial port parameters */
	tcgetattr(fd, &SerialPortSettings);     /* Get the current attributes of the Serial port */
	cfsetispeed(&SerialPortSettings, B9600); /* Set Read  Speed as 9600                       */
	cfsetospeed(&SerialPortSettings, B9600); /* Set Write Speed as 9600                       */
	SerialPortSettings.c_cflag &= ~PARENB;   /* Disables the Parity Enable bit(PARENB),So No Parity   */
	SerialPortSettings.c_cflag &= ~CSTOPB;   /* CSTOPB = 2 Stop bits,here it is cleared so 1 Stop bit */
	SerialPortSettings.c_cflag &= ~CSIZE;    /* Clears the mask for setting the data size             */
	SerialPortSettings.c_cflag |=  CS8;      /* Set the data bits = 8                                 */
	SerialPortSettings.c_cflag &= ~CRTSCTS;       /* No Hardware flow Control                         */
	SerialPortSettings.c_cflag |= CREAD | CLOCAL; /* Enable receiver,Ignore Modem Control lines       */
	SerialPortSettings.c_iflag &= ~(IXON | IXOFF | IXANY);          /* Disable XON/XOFF flow control both i/p and o/p */
	SerialPortSettings.c_iflag &= ~(ICANON | ECHO | ECHOE | ISIG);  /* Non Cannonical mode                            */
	SerialPortSettings.c_iflag &= ~(IGNBRK);  /* Non Cannonical mode                            */
	SerialPortSettings.c_oflag &= ~OPOST;/*No Output Processing*/
	SerialPortSettings.c_lflag = 0;

	/* Set the attributes to the termios structure*/
	if ((tcsetattr(fd, TCSANOW, &SerialPortSettings)) != 0) {
		fprintf(stderr, "\n  ERROR ! in Setting attributes");
		return -1;
	}

	return fd;
}

/* build the 42 byte serial data frame for LED bus */
int build_stream(char *buf, struct port_status *ports, int numports)
{
	int i = 0;
	int j = 2;
	int b0;
	int b1;
#ifndef XGS_NO_LED_OVERRIDE
	int p;
#endif

	buf[0] = 0xff;
	buf[1] = 0xff;

	for (i = 0; i < numports; i++) {
		b0 = 0;
		b1 = 0;
		if (ports[i].used) {
			/* Byte2, bits 15-8 */
			b0 |= ((ports[i].link & 0x1) << 6);
			b0 |= ((ports[i].tx_act & 0x1) << 7);
			/* Byte1, bits 7-0  */
			b1 |= ((ports[i].rx_act  & 0x1) << 0);
			if (ports[i].link == 1)
				b1 |= ports[i].ispeed;
#ifndef XGS_NO_LED_OVERRIDE
			/* See if we are overriding */
			p = ports[i].phy;
			if (port_lc[p].l.identify || port_lc[p].r.identify) {
				b0 = 0;
				b1 = 0;
				if (led_on) {
					b0 |= BIT(6);
					b1 |= 2;
				}
			}
			if (port_lc[p].l.under_control || port_lc[p].r.under_control) {
				b0 = 0;
				b1 = 0;
				if (port_lc[p].l.control_setting)
					b0 |= BIT(6);
				if (port_lc[p].r.control_setting) {
					b0 |= BIT(6);
					if (port_lc[p].r.control_setting == fast ||
					    port_lc[p].r.control_setting == medium)
						b1 |= 2;
					else if (port_lc[p].r.control_setting == slow)
						b1 |= 8;
				}
			}
#endif
		}

		buf[j] = b0;
		buf[j + 1] = b1;
		/* jump buffer counter by 2*/
		j = j + 2;
	}

	return 0;
}

/* transmit the 42 byte frame out the serial port */
int update_stream(int fd, char *buf, int len, int replay)
{
	int rc = 0;
	ssize_t wrc = 0;
	int i = 0;

	if (!buf)
		return -1;

	for (i = 0; i < replay; i++) {
		wrc = write(fd, buf, len);
		if (wrc != len)
			rc = -1;
	}

	return rc;
}

/* get status of all ports in *ports array */
int get_port_stats_8300(struct port_status *ports, int numPorts)
{
	int i = 0;
	uint64_t rx_pkt;
	uint64_t tx_pkt;
	uint32_t tmp;
	uint32_t tmp2;
	uint32_t cdr_lock;

	for (i = 0; i < numPorts; i++) {
		if (ports[i].used == 0)
			continue;
		// get rx / tx activity
		tx_csr_read8_by_paddr(ports[i].rx_act_addr, &rx_pkt);

		rx_pkt = rx_pkt & 0xffffffffffff;
		tx_csr_read8_by_paddr(ports[i].tx_act_addr, &tx_pkt);

		tx_pkt = tx_pkt & 0xffffffffffff;

		if (rx_pkt != ports[i].rx_act_last)
			ports[i].rx_act = 1;
		else
			ports[i].rx_act = 0;

		if (tx_pkt != ports[i].tx_act_last)
			ports[i].tx_act = 1;
		else
			ports[i].tx_act = 0;

		ports[i].rx_act_last = rx_pkt;
		ports[i].tx_act_last = tx_pkt;

		// get speed status
		tx_csr_read4_by_paddr(ports[i].speed_addr, &tmp);
		ports[i].speed = (tmp >> 8) & 0x7;

		// get link status
		tx_csr_read4_by_paddr(ports[i].cdr_lock_addr, &cdr_lock);
		cdr_lock = (cdr_lock >> ports[i].cdr_shift) & 1;
		if (ports[i].speed == M10G_R) {
			tx_csr_read4_by_paddr(ports[i].link_addr_10G, &tmp);
			ports[i].link = (tmp >> 12) & 0x1 & cdr_lock;
			ports[i].ispeed = 2;
		} else {
			tx_csr_read4_by_paddr(ports[i].link_addr_1G, &tmp);
			tx_csr_read4_by_paddr(ports[i].link_addr_1G_2, &tmp2);

			tmp = (tmp >> 1) & 0x1;
			tmp2 = (tmp2 >> 2) & 0x1;
			ports[i].link = tmp & tmp2 & cdr_lock;

			ports[i].ispeed = 8;
		}
	}

	return 0;
}

#ifndef XGS_NO_LED_OVERRIDE
int get_port_stats_9600(struct port_status *ports, int numPorts)
{
	int i = 0;
	uint32_t l1;
	uint32_t l2;
	uint32_t cdr;
	uint64_t sr;

	for (i = 0; i < numPorts; i++) {
		if (ports[i].used == 0)
			continue;
		// get speed status
		tx_csr_read8_by_paddr(ports[i].speed_addr, &sr);
		ports[i].speed = (sr >> 40) & 0xf;
		// get link status
		ports[i].ispeed = 0;
		tx_csr_read4_by_paddr(ports[i].cdr_lock_addr, &cdr);
		if (cn96xx_d0)
			cdr = (cdr >> 4);
		cdr &= 1;
		if (ports[i].speed == M10G_R || ports[i].speed == M25G_R) {
			tx_csr_read4_by_paddr(ports[i].link_addr_10G, &l1);
			tx_csr_read4_by_paddr(ports[i].link_addr_10G_2, &l2);
			ports[i].link = 0;
			l1 = (l1 >> 2) & 1;
			l2 = l2 & 3;
			ports[i].link = 0;
			if (l1 && !l2 && cdr)
				ports[i].link = 1;
			if (ports[i].link) {
				if (ports[i].speed == M10G_R)
					ports[i].ispeed = 2;
				if (ports[i].speed == M25G_R)
					ports[i].ispeed = 3;
			}
		} else {
			tx_csr_read4_by_paddr(ports[i].link_addr_1G, &l1);
			ports[i].link = ((l1 >> 2) & 0x1) & cdr;
			if (ports[i].link)
				ports[i].ispeed = 1;
		}
	}
	return 0;
}
#endif

static int test_eth_for_port(struct xgs_plt_handle *xph, int eth, struct xgs_plt_port *port)
{
	int rc = 0;
	struct xgs_plt_port eport;
	char key[128];
	const char *me;

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "%s.eth%d.port", me, eth);
	rc = xgs_plt_get_port(xph, key, &eport);
	if (rc < 0)
		goto exit;
	if (!memcmp(&eport, port, sizeof(eport)))
		rc = 1;
exit:
	return rc;
}

static int find_phy_from_port(struct xgs_plt_handle *xph, struct xgs_plt_port *port, int *phy)
{
	int rc = 0;
	int phy_count;
	int p;
	int count;
	char key[128];
	const char *me;
	const char *eth;
	int e[4];
	int i;

	phy_count = xgs_plt_get_phy_count(xph);
	me = xgs_plt_get_me(xph);
	for (p = 0; p < phy_count; p++) {
		snprintf(key, sizeof(key), "%s.phy%d.eth", me, p);
		eth = xgs_plt_get(xph, key);
		if (!eth) {
			rc = -1;
			goto exit;
		}
		count = sscanf(eth, "%i:%i:%i:%i", &e[0], &e[1], &e[2], &e[3]);
		if (count != 4 && count != 1) {
			rc = -1;
			goto exit;
		}
		for (i = 0; i < count; i++) {
			rc = test_eth_for_port(xph, e[i], port);
			if (rc < 0)
				goto exit;
			if (rc) {
				*phy = p;
				rc = 1;
				goto exit;
			}
		}
	}
exit:
	return rc;
}

/* system specific init tasks */
static int prep_system(struct xgs_plt_handle *xph, struct xgs_led_state *xgs_leds)
{
	int rc = 0;
	int i = 0;
	int bgx;
	int lane;
	int gser;
	int gser_lane;
	int numports;
	const char *system;
	struct xgs_plt_port port;
	int phy;
#ifndef XGS_NO_LED_OVERRIDE
	int count;
	char key[128];
	const char *ledspeed;
	unsigned long reg_val;
#endif

	xgs_leds->initialized = 0;
	/* Get Platform Model */
	system = xgs_plt_me_get(xph, "assembly.partno");
	if (!system) {
		fprintf(stderr, "error getting assembly type\n");
		return -1;
	}

	if (!strncmp(system, "AMDA0202", 8)) {
		numports = 20;
		char dev[16] = "/dev/ttyAMA2";

		/* create port list and serial stream write buffer */
		xgs_leds->ports = (struct port_status *)calloc(sizeof(struct port_status), numports);
		if (!xgs_leds->ports) {
			fprintf(stderr, "%s - failed to calloc xgs_leds->ports struct\n", __func__);
			return -1;
		}

		/* create write buffer for serial updates */
		xgs_leds->write_buf = (char *)calloc(sizeof(char), (numports + 1) * 2);
		if (!xgs_leds->write_buf) {
			fprintf(stderr, "%s - failed to calloc xgs_leds->ports struct\n", __func__);
			free(xgs_leds->ports);
			return -1;
		}

		/* open serial port */
		xgs_leds->uart = init_serial_port(dev);
		if (xgs_leds->uart < 0) {
			fprintf(stderr, "uart open failed\n");
			free(xgs_leds->ports);
			free(xgs_leds->write_buf);
			return -1;
		}

		/* configure shared GPIO pins for UART2 functionality */
		tx_csr_write4_by_paddr(UART_GPIO_MUX, 0x1270001);

		xgs_leds->numports = numports;

		/* iterate through max number of ports supported by the system */
		for (i = 0; i < numports; i++) {
			/* static assignment of bgx/lane for each position in LED stream*/
			if (i == 8) {
				bgx  = 2;
				lane = 1;
				gser = 6;
				gser_lane = 0;
			} else if (i == 18) {
				bgx  = 2;
				lane = 0;
				gser = 5;
				gser_lane = 0;
			} else if (i >= 10 && i <= 17) {
				bgx  =  (i - 10) / 4;
				lane =  (i - 10) % 4;
				gser  =  (i - 10) / 4 + 2;
				gser_lane = (i - 10) % 4;
			} else {
				continue;
			}

			/* populate port struct */
			xgs_leds->ports[i].bgx_num = bgx;
			xgs_leds->ports[i].bgx_cmr = lane;
			xgs_leds->ports[i].rx_act_addr = BGX_CMR_RX_STAT0 + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].tx_act_addr = BGX_CMR_TX_STAT4 + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].speed_addr = BGX_CMR_CONFIG + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].link_addr_10G = BGX_SPU_BR_STATUS1 + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].link_addr_1G = BGX_GMP_PCS_RX_SYNC + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].link_addr_1G_2 = BGX_GMP_PCS_MR_STATUS + (0x1000000 * bgx) + (0x100000 * lane);
			xgs_leds->ports[i].cdr_lock_addr = GSER_RX_EIE_DETSTS + (0x1000000 * gser);
			xgs_leds->ports[i].cdr_shift = 8 + gser_lane;
		}
		port.device = 0;
		port.mac_port = 12;
		rc = find_phy_from_port(xph, &port, &phy);
		if (rc > 0) {
			xgs_leds->ports[8].used = 1;
			xgs_leds->ports[8].phy = phy;
		}
		port.device = 0;
		port.mac_port = 10;
		rc = find_phy_from_port(xph, &port, &phy);
		if (rc > 0) {
			xgs_leds->ports[18].used = 1;
			xgs_leds->ports[18].phy = phy;
		}
		for (i = 10; i < 18; i++) {
			port.device = 0;
			port.mac_port = i - 10;
			rc = find_phy_from_port(xph, &port, &phy);
			if (rc > 0) {
				xgs_leds->ports[i].used = 1;
				xgs_leds->ports[i].phy = phy;
			}
		}
		xgs_leds->initialized = 1;
	}
#ifndef XGS_NO_LED_OVERRIDE
	if (!strncmp(system, "AMDA0203", 8) ||
	    !strncmp(system, "AMDA0228", 8)) {
		/* Read the chip type for 1UL */
		asm("mrs %0, MIDR_EL1" : "=r" (reg_val));
		if ((reg_val & 0xf0ff0) == 0x30b20) {
			syslog(LOG_LOCAL6 | LOG_INFO, "%s CN96XX DX silicon detected\n",
			       get_timestamp());
			cn96xx_d0 = 1;
		} else {
			syslog(LOG_LOCAL6 | LOG_INFO, "%s CN96XX CX silicon detected\n",
			       get_timestamp());
		}
		led_get_xch();
		numports = 4;

		/* create port list and serial stream write buffer */
		xgs_leds->ports = (struct port_status *)calloc(sizeof(struct port_status), numports);
		if (!xgs_leds->ports) {
			fprintf(stderr, "%s - failed to calloc xgs_leds->ports struct\n", __func__);
			return -1;
		}

		xgs_leds->numports = numports;

		/* iterate through max number of ports supported by the system */
		for (i = 0; i < numports; i++) {
			/* static assignment of bgx/lane */
			bgx  =  i / 4 + 1;
			lane =  i % 4;

			/* populate port struct */
			xgs_leds->ports[i].bgx_num = bgx;
			xgs_leds->ports[i].bgx_cmr = lane;
			xgs_leds->ports[i].speed_addr = CGX_CMR_CONFIG + (0x1000000 * bgx) + (0x40000 * lane);
			xgs_leds->ports[i].link_addr_10G = CGX_SPU_STATUS1 + (0x1000000 * bgx) + (0x40000 * lane);
			xgs_leds->ports[i].link_addr_10G_2 = CGX_SMU_RX_CTL + (0x1000000 * bgx) + (0x40000 * lane);
			xgs_leds->ports[i].link_addr_1G = CGX_GMP_PCS_MR_STATUS + (0x1000000 * bgx) + (0x40000 * lane);
			if (!cn96xx_d0)
				xgs_leds->ports[i].cdr_lock_addr = GSERR_LN_CDR_RXCLK_DLPF_STATUS5 + (0x4000 * lane);
			else
				xgs_leds->ports[i].cdr_lock_addr =  GSERR_LANE_STATUS_BSTS + (0x8 * lane);
		}
		for (i = 0; i < numports; i++) {
			port.device = 0;
			port.mac_port = i;
			rc = find_phy_from_port(xph, &port, &phy);
			if (rc > 0) {
				snprintf(key, sizeof(key), "phy%d.ledspeed", phy);
				ledspeed = xgs_plt_me_get(xph, key);
				if (!ledspeed)
					continue;
				count = sscanf(ledspeed, "cpld:%i:%i", &xgs_leds->ports[i].cpld_reg, &xgs_leds->ports[i].cpld_shift);
				if (count == 2) {
					xgs_leds->ports[i].used = 1;
					xgs_leds->ports[i].phy = phy;
					xgs_leds->ports[i].last_ispeed = -1;
				}
			}
		}
		xgs_leds->initialized = 2;
	}
#endif
	return 0;
}

/*
 * Main initialization routine, Must be called before using poll or de-init functions
 * on successful init, xgs_leds will be populated with all required port tracking fields and
 * the initialized field will be set to 1.
 * On failure the initialized field will be set to 0, the polling function will simply return 0 if
 * the initialized field on the xgs_leds struct is not set.
 * inputs
 *      xph - handle to platform database
 *      xgs_leds - pointer to xgs_leds struct. must persist across all polling calls.
 *      rate - skip rate. rate in which the polling function should update the LED bus output
 *          0 = update on every call, 1 = update ever other call, 2 = update 1/3 calls, etc..
 */

int xgs_led_bus_init(struct xgs_plt_handle *xph, struct xgs_led_state *xgs_leds, int rate)
{
	int  ret;

	memset(xgs_leds, 0, sizeof(struct xgs_led_state));

	// Setup register access
	ret = xgs_reg_init();
	if (ret) {
		fprintf(stderr, "Error: xgs_reg library init\n");
		return -1;
	}

	/* run system specific init */
	ret = prep_system(xph, xgs_leds);
	xgs_leds->rate = rate;
	xgs_leds->rate_ctr = 0;

	return ret;
}

#ifndef XGS_NO_LED_OVERRIDE
static int ledspeed_update_cpld(struct port_status *ports, int numports)
{
	int rc = 0;
	int i;
	int p;
	uint32_t data;

	for (i = 0; i < numports; i++) {
		if (ports[i].used) {
			p = ports[i].phy;
			if (!port_lc[p].r.identify && !port_lc[p].r.under_control) {
				if (ports[i].last_ispeed != ports[i].ispeed) {
					rc = xgs_cpld_read(led_xch, 0, ports[i].cpld_reg, &data);
					if (rc < 0)
						goto exit;
					data &= ~(3 << ports[i].cpld_shift);
					data |= (ports[i].ispeed & 3) << ports[i].cpld_shift;
					rc = xgs_cpld_write(led_xch, 0, ports[i].cpld_reg, data);
					if (rc < 0)
						goto exit;
				}
				ports[i].last_ispeed = ports[i].ispeed;
			}
		}
	}
	rc = 0;
exit:
	return rc;
}
#endif

/*
 * main polling function. when called it will update all port
 * statistics used to track link state, activity, and speed and update
 * the serial stream with the new values.
 */
int xgs_led_bus_poll(struct xgs_led_state *xgs_leds)
{
	int ret;

	// if init was not run or if model type is not supported
	if (xgs_leds->initialized == 1) {
		if (xgs_leds->rate_ctr >= xgs_leds->rate) {
			/* make sure uart buffer is flushed */
			tcdrain(xgs_leds->uart);

			/* get port status */
			ret = get_port_stats_8300(xgs_leds->ports, xgs_leds->numports);
			if (ret) {
				printf("failed to get port stats\n");
				return ret;
			}

			/* build bit stream */
			ret = build_stream(xgs_leds->write_buf, xgs_leds->ports, xgs_leds->numports);
			if (ret) {
				printf("failed to build write buffer\n");
				return ret;
			}

			// update bit stream
			ret = update_stream(xgs_leds->uart, xgs_leds->write_buf, (xgs_leds->numports + 1) * 2, 1);
			if (ret) {
				printf("failed to transmit write buffer\n");
				return ret;
			}
			xgs_leds->rate_ctr = 0;
		} else {
			xgs_leds->rate_ctr++;
		}
	}
#ifndef XGS_NO_LED_OVERRIDE

	if (xgs_leds->initialized == 2) {
		/* get port status */
		ret = get_port_stats_9600(xgs_leds->ports, xgs_leds->numports);
		if (ret) {
			printf("failed to get port stats\n");
			return ret;
		}
		ret = ledspeed_update_cpld(xgs_leds->ports, xgs_leds->numports);
		if (ret) {
			printf("failed in ledspeed_update_cpld\n");
			return ret;
		}
	}
#endif

	return 0;
}

/* Manually exersize LED behavior for testing/init purposes */
int led_set(struct xgs_led_state *xgs_leds, int action, int speed_sel, int blink_count)
{
	char port_buffer[2];
	int blink_toggle = 0;
	int i;
	int j;

	if (action != 2)
		blink_count = 1;

	for (j = 0; j < blink_count; j++) {
		// if action is 0, set all port bytes to 0x00
		if (action == 0) {
			printf("Disabling all LEDs (Link down / No Activity)\n");
			port_buffer[0] = 0x00;
			port_buffer[1] = 0x00;
			notdone = 0;
		} else if (action == 1) {
			// if action is 1, set all port bits to link up, no activity
			printf("Enabling all LEDs (Link up, no Activity\n");
			port_buffer[0] = 0x40;
			port_buffer[1] = 0x00 | speed_sel;
			notdone = 0;
		} else {
			printf("Enabling all LEDs, Toggling Link Activity\n");
			if (blink_toggle == 0) {
				port_buffer[0] = 0x40;
				port_buffer[1] = 0x00 | speed_sel;
				blink_toggle = 1;
			} else {
				port_buffer[0] = 0xc0;
				port_buffer[1] = 0x01 | speed_sel;
				blink_toggle = 0;
			}
		}

		if (xgs_leds->write_buf) {
			xgs_leds->write_buf[0] = 0xff;
			xgs_leds->write_buf[1] = 0xff;

			for (i = 2; i < 42; i = i + 2) {
				xgs_leds->write_buf[i]   = port_buffer[0];
				xgs_leds->write_buf[i + 1] = port_buffer[1];
			}
		}

		update_stream(xgs_leds->uart, xgs_leds->write_buf, (xgs_leds->numports + 1) * 2, 10);

		sleep(1);

		tcflush(xgs_leds->uart, TCIOFLUSH);
	}

	return 0;
}

/* clean-up function */
int xgs_led_bus_deinit(struct xgs_led_state *xgs_leds)
{
	if (xgs_leds->initialized == 1) {
		//turn off all LEDs
		led_set(xgs_leds, 0, 0, 0);
		close(xgs_leds->uart);
		free(xgs_leds->write_buf);
		free(xgs_leds->ports);
	}

	return 0;
};

#endif
