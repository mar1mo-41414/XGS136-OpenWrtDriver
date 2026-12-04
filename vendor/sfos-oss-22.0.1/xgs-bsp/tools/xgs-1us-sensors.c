/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <getopt.h>

#include "xgs_1us_sensors.h"

uint32_t block_id;

void usage(const char *program)
{
	printf("Usage: %s options\n"
	       "\n"
	       "  -a     All print options.\n"
	       "  -v     Print CPLD version.\n"
	       "  -b     Print CPLD block ID.\n"
	       "  -c     Print CPU temperature.\n"
	       "  -n     Print NPU temperature.\n"
	       "  -i     Print Inlet/Outlet temperature.\n"
	       "  -m     Print minimum fan speed.\n"
	       "  -f     Print fan 0 speed.\n"
	       "  -g     Print fan 0 under speed error flag.\n"
	       "  -o     Clear fan 0 under speed error flag.\n"
	       "  -j     Print fan 1 speed.\n"
	       "  -k     Print fan 1 under speed error flag.\n"
	       "  -l     Clear fan 1 under speed error flag.\n"
	       "  -r     Print reset flag 0.\n"
	       "  -s     Clear reset flag 0.\n"
	       "  -t     Print reset flag 1.\n"
	       "  -u     Clear reset flag 1.\n"
	       "  -p     Print power supply good flags.\n"
	       "  -h     Display this help information.\n"
	       , program);
}

int main(int argc, char *argv[])
{
	int rc;
	float temperature;
	float intemp;
	float outtemp;
	uint32_t data;
	int speed;
	int flag;
	int internal;
	int external;
	struct xgs_eeprom_handle *xih;
	int v_opt = 0;
	int b_opt = 0;
	int c_opt = 0;
	int n_opt = 0;
	int i_opt = 0;
	int m_opt = 0;
	int f_opt = 0;
	int g_opt = 0;
	int o_opt = 0;
	int j_opt = 0;
	int k_opt = 0;
	int l_opt = 0;
	int r_opt = 0;
	int s_opt = 0;
	int t_opt = 0;
	int u_opt = 0;
	int p_opt = 0;
	int c;
	int longindex;
	struct option options[] = {
		{ "all",             0, NULL, 'a' },
		{ "version",         0, NULL, 'v' },
		{ "blockid",         0, NULL, 'b' },
		{ "cpu-temp",        0, NULL, 'c' },
		{ "npu-temp",        0, NULL, 'n' },
		{ "inlet-temp",      0, NULL, 'i' },
		{ "min-fan-speed",   0, NULL, 'm' },
		{ "fan0-speed",      0, NULL, 'f' },
		{ "fan0-flag",       0, NULL, 'g' },
		{ "clear-fan0-flag", 0, NULL, 'o' },
		{ "fan1-speed",      0, NULL, 'j' },
		{ "fan1-flag",       0, NULL, 'k' },
		{ "clear-fan1-flag", 0, NULL, 'l' },
		{ "reset-flag0",     0, NULL, 'r' },
		{ "clear-flag0",     0, NULL, 's' },
		{ "reset-flag1",     0, NULL, 't' },
		{ "clear-flag1",     0, NULL, 'u' },
		{ "power",           0, NULL, 'p' },
		{ "help",            0, NULL, 'h' }
	};

	while ((c = getopt_long(argc, argv, "avbcnimfgojklrstuph", options, &longindex)) != -1) {
		switch (c) {
		case 'a':
			v_opt = 1;
			b_opt = 1;
			c_opt = 1;
			n_opt = 1;
			i_opt = 1;
			m_opt = 1;
			f_opt = 1;
			g_opt = 1;
			j_opt = 1;
			k_opt = 1;
			r_opt = 1;
			t_opt = 1;
			p_opt = 1;
			break;
		case 'v':
			v_opt = 1;
			break;
		case 'b':
			b_opt = 1;
			break;
		case 'c':
			c_opt = 1;
			break;
		case 'n':
			n_opt = 1;
			break;
		case 'i':
			i_opt = 1;
			break;
		case 'm':
			m_opt = 1;
			break;
		case 'f':
			f_opt = 1;
			break;
		case 'g':
			g_opt = 1;
			break;
		case 'o':
			o_opt = 1;
			break;
		case 'j':
			j_opt = 1;
			break;
		case 'k':
			k_opt = 1;
			break;
		case 'l':
			l_opt = 1;
			break;
		case 'r':
			r_opt = 1;
			break;
		case 's':
			s_opt = 1;
			break;
		case 't':
			t_opt = 1;
			break;
		case 'u':
			u_opt = 1;
			break;
		case 'p':
			p_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			exit(EXIT_SUCCESS);
		default:
			usage(argv[0]);
			exit(EXIT_FAILURE);
		}
	}

	xih = xgs_1us_sensor_open();
	if (!xih) {
		fprintf(stderr, "Error with xgs_1us_sensor_open %s\n", strerror(errno));
		goto error_exit;
	}
	rc = xgs_1us_sensor_read_block_id(xih, &block_id);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_1us_sensor_read_block_id %s\n", strerror(errno));
		goto error_exit;
	}
	if (block_id == 0xb082) {
		c_opt = 0;
		n_opt = 0;
	}
	if (v_opt) {
		rc = xgs_1us_sensor_read_version(xih, &data);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_version %s\n", strerror(errno));
			goto error_exit;
		}
		printf("CPLD VERSION 0x%8.8x\n", data);
	}
	if (b_opt)
		printf("CPLD BLOCKID 0x%8.8x\n", block_id);
	if (c_opt) {
		rc = xgs_1us_sensor_read_cpu_temperature(xih, &temperature);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_cpu_temperature %s\n", strerror(errno));
			goto error_exit;
		}
		printf("CPU Temperature %f\n", temperature);
	}
	if (n_opt) {
		rc = xgs_1us_sensor_read_npu_temperature(xih, &temperature);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_npu_temperature %s\n", strerror(errno));
			goto error_exit;
		}
		printf("NPU Temperature %f\n", temperature);
	}
	if (i_opt) {
		if (block_id == 0xb082) {
			rc = xgs_1us_80_sensor_read_temperature(xih, &outtemp, &intemp);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_1us_80_sensor_read_temperature %s\n", strerror(errno));
				goto error_exit;
			}
			printf("INLET Temperature %f\n", intemp);
			printf("OUTLET Temperature %f\n", outtemp);
		} else {
			rc = xgs_1us_sensor_read_inlet_temperature(xih, &intemp);
			if (rc < 0) {
				fprintf(stderr, "Error with xgs_1us_sensor_read_inlet_temperature %s\n", strerror(errno));
				goto error_exit;
			}
			printf("INLET Temperature %f\n", intemp);
		}
	}
	if (m_opt) {
		rc = xgs_1us_sensor_read_minimum_fan_speed(xih, &speed);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_minimum_fan_speed %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Minimum Fan speed %d\n", speed);
	}
	if (f_opt) {
		rc = xgs_1us_sensor_read_fan0_speed(xih, &speed);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_fan0_speed %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Fan 0 speed %d\n", speed);
	}
	if (g_opt) {
		rc = xgs_1us_sensor_read_fan0_under_flag(xih, &flag);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_fan0_under_flag %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Fan 0 under speed flag %d\n", flag);
	}
	if (o_opt) {
		rc = xgs_1us_sensor_clear_fan0_under_flag(xih);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_clear_fan0_under_flag %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (j_opt) {
		rc = xgs_1us_sensor_read_fan1_speed(xih, &speed);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_fan1_speed %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Fan 1 speed %d\n", speed);
	}
	if (k_opt) {
		rc = xgs_1us_sensor_read_fan1_under_flag(xih, &flag);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_fan1_under_flag %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Fan 1 under speed flag %d\n", flag);
	}
	if (l_opt) {
		rc = xgs_1us_sensor_clear_fan1_under_flag(xih);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_clear_fan1_under_flag %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (r_opt) {
		rc = xgs_1us_sensor_read_reset_flag0(xih, &flag);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_reset_flag0 %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Reset flag 0 %d\n", flag);
	}
	if (s_opt) {
		rc = xgs_1us_sensor_clear_reset_flag0(xih);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_clear_reset_flag0 %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (t_opt) {
		rc = xgs_1us_sensor_read_reset_flag1(xih, &flag);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_reset_flag1 %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Reset flag 1 %d\n", flag);
	}
	if (u_opt) {
		rc = xgs_1us_sensor_clear_reset_flag1(xih);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_clear_reset_flag1 %s\n", strerror(errno));
			goto error_exit;
		}
	}
	if (p_opt) {
		rc = xgs_1us_sensor_read_power_supplies_good(xih, &internal, &external);
		if (rc < 0) {
			fprintf(stderr, "Error with xgs_1us_sensor_read_power_supplies_good %s\n", strerror(errno));
			goto error_exit;
		}
		printf("Power supply good flags internal %d external %d\n", internal, external);
	}

	xgs_1us_sensors_close(xih);
	goto exit;
error_exit:
	if (xih)
		xgs_1us_sensors_close(xih);
	exit(EXIT_FAILURE);
exit:
	exit(EXIT_SUCCESS);
}
