/*
 * Copyright Sophos
 */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <getopt.h>
#include <xgs_poe.h>
#include <math.h>
#include <string.h>

enum xgs_poe_options {
	unsupported,
	get_port_info,
	get_module_info,
	set_module_guard_band,
	set_port_priority,
	set_port_max_power,
	set_port_max_power_mode,
	set_port_power_control,
	get_all_mod_port_info,
};

static void usage(const char *program)
{
	printf("Usage:\n"
	       "%s [options] [commands]\n"
	       "\n"
	       "Options:\n"
	       "  -m, --mod-id <arg> [mod-id|all]      display information for one or for all modules\n"
	       "  -p, --port-label <arg> [port|all]    display information for one or for all ports\n"
	       "  -e, --all                            display information for all modules and all ports\n"
	       "\nCommands:\n"
	       "  -g, --guard-band=VALUE               set the guard band value for a module.\n"
	       "                                       Default is 6W for each module.\n\n"
	       "  -r, --priority=LOW|MEDIUM|HIGH       set the priority for a port.\n"
	       "                                       All ports have priority LOW at startup.\n\n"
	       "  -a, --max-power=VALUE                set max power for a port.\n"
	       "                                       Default is 0W at startup on each port.\n"
	       "                                       Valid range for power is 0W to 30W.\n\n"
	       "                                       For devices that don't allow 1W\n"
	       "                                       resolution AT and AF are used.\n\n"
	       "  -o, --power=ON|OFF|RESET             set power state for a port.\n"
	       "                                       All ports are ON at startup.\n\n"
	       "  -i, --init                           Initilise all module based ports to 30W.\n"
	       "  -h, --help                           show this help message and exit\n",
	       program);
}

static void xgs_poe_decode_port_detection_status(int detection_status, const char **result)
{
	switch (detection_status) {
	case 0:
		*result = "Unknown";
		break;
	case 1:
		*result = "Short";
		break;
	case 2:
		*result = "High cpd";
		break;
	case 3:
		*result = "Low RSIG";
		break;
	case 4:
		*result = "Good";
		break;
	case 5:
		*result = "High RSIG";
		break;
	case 6:
		*result = "Open Circuit";
		break;
	default:
		*result = "Error";
		break;
	}
}

static void xgs_poe_decode_port_classification_status(int classification_status, const char **result)
{
	switch (classification_status) {
	case 0:
		*result = "Unknown";
		break;
	case 1:
		*result = "Class 1";
		break;
	case 2:
		*result = "Class 2";
		break;
	case 3:
		*result = "Class 3";
		break;
	case 4:
		*result = "Class 4";
		break;
	case 5:
		*result = "Error";
		break;
	case 6:
		*result = "Class 0";
		break;
	case 7:
		*result = "Over-current";
		break;
	default:
		*result = "Error";
		break;
	}
}

static void xgs_poe_decode_port_priority(port_priority priority, const char **result)
{
	switch (priority) {
	case LOW:
		*result = "LOW";
		break;
	case MEDIUM:
		*result = "MEDIUM";
		break;
	case HIGH:
		*result = "HIGH";
		break;
	default:
		*result = "Error";
		break;
	}
}

static void xgs_poe_decode_voltage(uint32_t inst_vtg, float *result)
{
	*result = inst_vtg * 5.835 / pow(10, 3);
}

static void xgs_poe_decode_current(uint32_t inst_curr, float *result)
{
	*result = inst_curr * 122.07 / pow(10, 3);
}

static int xgs_poe_port_print_info(struct xgs_poe_handle *xpoeh, const char *port)
{
	static int call_count;
	float inst_vtg;
	float inst_curr;
	const char *detection_status;
	const char *classification_status;
	const char *priority;
	struct xgs_poe_port_info port_info;
	int ret;
	int mode;
	char power_limit_s[30];

	ret = xgs_poe_port_get_info(xpoeh, port, &port_info);
	if (ret)
		return ret;

	xgs_poe_decode_port_detection_status(port_info.detection_status, &detection_status);
	xgs_poe_decode_port_classification_status(port_info.classified_power_class, &classification_status);
	xgs_poe_decode_port_priority(port_info.priority, &priority);

	snprintf(power_limit_s, sizeof(power_limit_s), "%14d", port_info.allocated_power_limit);
	if (port_info.mod_type) {
		ret = xgs_poe_port_get_power_mode(xpoeh, port, &mode);
		if (ret)
			return ret;
		if (mode == 'T')
			snprintf(power_limit_s, sizeof(power_limit_s), "%s", "            AT");
		else
			snprintf(power_limit_s, sizeof(power_limit_s), "%s", "            AF");
	}
	if (!call_count) {
		printf("%133s\n", "|----------Instantaneous--------|");
		printf("%s|%s|%s|%s|%s|%s|%s|%s|%s|%s\n", "Port Label", "Power Enabled", "Power Good", "Detection(Valid?)",
		       "Classification(Valid?)", "Priority", "Power Limit(W)", "Power(W)", "Voltage(V)", "Current(mA)|");
		call_count++;
	}
	if (port_info.power_enabled) {
		xgs_poe_decode_voltage(port_info.instantaneous_voltage, &inst_vtg);
		xgs_poe_decode_current(port_info.instantaneous_current, &inst_curr);
		printf("%10s %13s %10s %14s(%d) %19s(%d) %8s %14s %8d %10.1f %11.0f\n",
		       port,
		       (port_info.power_enabled == 0) ? "No" : "Yes",
		       (port_info.power_good == 0) ? "No" : "Yes",
		       detection_status, port_info.detection_valid,
		       classification_status, port_info.classification_valid,
		       priority,
		       power_limit_s,
		       port_info.instantaneous_consumed_power,
		       inst_vtg,
		       inst_curr);
	} else {
		printf("%10s %13s %10s %14s(%d) %19s(%d) %8s %14s\n",
		       port,
		       (port_info.power_enabled == 0) ? "No" : "Yes",
		       (port_info.power_good == 0) ? "No" : "Yes",
		       detection_status, port_info.detection_valid,
		       classification_status, port_info.classification_valid,
		       priority,
		       power_limit_s);
	}
	return 0;
}

static int xgs_poe_port_print_info_all_ports(struct xgs_poe_handle *xpoeh)
{
	const char **ports;
	int port_count;
	int i;
	int ret;

	ret = xgs_poe_get_all_ports(xpoeh, &ports, &port_count);
	if (ret)
		return ret;
	for (i = 0; i < port_count; i++) {
		ret = xgs_poe_port_print_info(xpoeh, ports[i]);
		if (ret)
			return ret;
	}
	return 0;
}

static int xgs_poe_module_print_info(struct xgs_poe_handle *xpoeh, uint16_t mod_id)
{
	static int call_count;
	int i;
	char port_arr[64] = "";
	struct xgs_poe_module_ports ports;
	int port_count;
	int ret;
	struct xgs_poe_module_info mod_info;

	ret = xgs_poe_module_get_info(xpoeh, mod_id, &mod_info);
	if (ret)
		return ret;
	ret = xgs_poe_module_get_ports(xpoeh, mod_id, &ports, &port_count);
	if (ret)
		return ret;

	for (i = 0; i < port_count; i++) {
		strncat(port_arr, ports.port[i], sizeof(port_arr) - strlen(port_arr) - 1);
		strncat(port_arr, " ", sizeof(port_arr) - strlen(port_arr) - 1);
	}
	if (!call_count) {
		if (mod_info.mod_type)
			printf("\n%s|%s|%s|%s|\n", "Module ID", "Module Status", "PoE Ports List",
			       "Max. Budget(W)");
		else
			printf("\n%s|%s|%s|%s|%s|%s|%s\n", "Module ID", "Module Status", "PoE Ports List",
			       "Max. Budget(W)", "Allocated Budget(W)", "Consumed Budget(W)", "Guard Band(W)|");
		call_count++;
	}
	if (mod_info.mod_type)
		printf("%9d %13s %15s %13d\n",
		       mod_id,
		       ((mod_info.mod_status == 0x32) || (mod_info.mod_status == 0x33)) ? "Good" : "Fault",
		       port_arr, mod_info.power_budget);
	else
		printf("%9d %13s %15s %13d %19d %18d %13d\n",
		       mod_id,
		       ((mod_info.mod_status == 0x32) || (mod_info.mod_status == 0x33)) ? "Good" : "Fault",
		       port_arr, mod_info.power_budget,
		       mod_info.allocated_pse_power_budget,
		       mod_info.consumed_pse_power,
		       mod_info.guard_band);
	return 0;
}

static int xgs_poe_module_print_info_all_modules(struct xgs_poe_handle *xpoeh)
{
	int i;
	const uint16_t *mod_ids;
	int mod_count;
	int ret;

	ret = xgs_poe_module_get_modules(xpoeh, &mod_ids, &mod_count);
	if (ret)
		return ret;

	for (i = 0; i < mod_count; i++) {
		ret = xgs_poe_module_print_info(xpoeh, mod_ids[i]);
		if (ret)
			return ret;
	}
	return 0;
}

static int xgs_poe_port_check_validity(const char *port, const char **ports, int count)
{
	if (!port) {
		errno = EINVAL;
		return -1;
	}
	while (count > 0) {
		if (!strcmp(port, ports[count - 1]))
			return 0;
		count--;
	}
	errno = EINVAL;
	return -1;
}

static int xgs_poe_module_check_validity(uint16_t mod_id, const uint16_t *modules, int count)
{
	while (count > 0) {
		if (mod_id == modules[count - 1])
			return 0;
		count--;
	}
	errno = EINVAL;
	return -1;
}

static int xgs_poe_init_default(struct xgs_poe_handle *xpoeh, const char **ports, int port_count)
{
	int ret = 0;
	int i;
	struct xgs_poe_port_info port_info;
	port_priority priority;

	for (i = 0; i < port_count; i++) {
		ret = xgs_poe_port_get_info(xpoeh, ports[i], &port_info);
		if (ret) {
			fprintf(stderr, "Error with xgs_poe_port_get_info for %s %s\n", ports[i], strerror(errno));
			goto exit;
		}
		if (port_info.mod_type)
			continue;
		ret = xgs_poe_port_set_power_limit(xpoeh, ports[i], 30);
		if (ret) {
			fprintf(stderr, "Error setting poe power limit for port %s %s\n", ports[i], strerror(errno));
			goto exit;
		}
		priority = LOW;
		if (ports[i][1] == '1' || ports[i][1] == '5')
			priority = HIGH;
		if (ports[i][1] == '2' || ports[i][1] == '6')
			priority = MEDIUM;
		ret = xgs_poe_port_set_priority(xpoeh, ports[i], priority);
		if (ret) {
			fprintf(stderr, "Error setting poe priority for port %s %s\n", ports[i], strerror(errno));
			goto exit;
		}
	}
	ret = 0;
exit:
	return ret;
}

int main(int argc, char **argv)
{
	const char *program = argv[0];
	int c;
	int option;
	int ret;
	int ret_errno;
	struct xgs_poe_handle *xpoeh;
	uint32_t guard_band = 0;
	uint32_t max_power = 0;
	const char *port = NULL;
	uint16_t mod_id = 0;
	int all_ports = 0;
	int all_modules = 0;
	char *temp;
	const uint16_t *mod_ids;
	const char **ports;
	int port_count;
	int mod_count;
	int port_flag = 0;
	int mod_flag = 0;
	int init_flag = 0;
	int power_mode = 0;
	enum xgs_poe_options poe_option = unsupported;
	port_priority priority = LOW;
	port_control control = OFF;
	const struct option options[] = {
		{.name = "port-label",     .has_arg = 1, .flag = NULL, .val = 'p'},
		{.name = "mod-id",         .has_arg = 1, .flag = NULL, .val = 'm'},
		{.name = "guard-band",     .has_arg = 1, .flag = NULL, .val = 'g'},
		{.name = "power",          .has_arg = 1, .flag = NULL, .val = 'o'},
		{.name = "priority",       .has_arg = 1, .flag = NULL, .val = 'r'},
		{.name = "max-power",      .has_arg = 1, .flag = NULL, .val = 'a'},
		{.name = "all",            .has_arg = 0, .flag = NULL, .val = 'e'},
		{.name = "init",           .has_arg = 0, .flag = NULL, .val = 'i'},
		{.name = "help",           .has_arg = 0, .flag = NULL, .val = 'h'},
		{NULL},
	};

	if (argc == 1) {
		usage(program);
		return EXIT_FAILURE;
	}
	xpoeh = xgs_poe_open();
	if (!xpoeh) {
		fprintf(stderr, "ERROR: xgs_poe_open: %s\n", strerror(errno));
		return EXIT_FAILURE;
	}
	while ((c = getopt_long(argc, argv, "p:m:g:o:r:a:eih", options, &option)) >= 0) {
		switch (c) {
		case 'p':
			if (port_flag) {
				fprintf(stderr, "Ports can be 'all' or a single port number: %s\n", strerror(ENOTSUP));
				ret = EXIT_FAILURE;
				goto exit;
			}
			poe_option = get_port_info;
			if (!strcasecmp(optarg, "all"))
				all_ports = 1;
			else
				port = optarg;
			port_flag = 1;
			break;
		case 'm':
			if (mod_flag) {
				fprintf(stderr, "Modules can be 'all' or a single id: %s\n", strerror(ENOTSUP));
				ret = EXIT_FAILURE;
				goto exit;
			}
			poe_option = get_module_info;
			if (!strcasecmp(optarg, "all")) {
				all_modules = 1;
			} else {
				mod_id = strtoul(optarg, &temp, 0);
				if (*temp != '\0') {
					fprintf(stderr, "%s: %s\n", optarg, strerror(errno));
					ret = EXIT_FAILURE;
					goto exit;
				}
			}
			mod_flag = 1;
			break;
		case 'g':
			poe_option = set_module_guard_band;
			guard_band = (uint32_t)strtoul(optarg, &temp, 0);
			if (*temp != '\0') {
				fprintf(stderr, "Value must be a number: %s\n", strerror(EINVAL));
				ret = EXIT_FAILURE;
				goto exit;
			}
			break;
		case 'r':
			poe_option = set_port_priority;
			if (!strcasecmp(optarg, "LOW")) {
				priority = LOW;
			} else if (!strcasecmp(optarg, "MEDIUM")) {
				priority = MEDIUM;
			} else if (!strcasecmp(optarg, "HIGH")) {
				priority = HIGH;
			} else {
				fprintf(stderr, "%s: %s\n", optarg, strerror(EINVAL));
				ret = EXIT_FAILURE;
				goto exit;
			}
			port_flag = 1;
			break;
		case 'o':
			poe_option = set_port_power_control;
			if (!strcasecmp(optarg, "ON")) {
				control = ON;
			} else if (!strcasecmp(optarg, "OFF")) {
				control = OFF;
			} else if (!strcasecmp(optarg, "RESET")) {
				control = RESET;
			} else {
				fprintf(stderr, "%s: %s\n", optarg, strerror(EINVAL));
				ret = EXIT_FAILURE;
				goto exit;
			}
			port_flag = 1;
			break;
		case 'a':
			if (!strcasecmp(optarg, "AT")) {
				poe_option = set_port_max_power_mode;
				power_mode = 'T';
			} else if (!strcasecmp(optarg, "AF")) {
				poe_option = set_port_max_power_mode;
				power_mode = 'F';
			} else {
				poe_option = set_port_max_power;
				max_power = (uint32_t)strtoul(optarg, &temp, 0);
				if (*temp != '\0') {
					fprintf(stderr, "Value must be a number: %s\n", strerror(EINVAL));
					ret = EXIT_FAILURE;
					goto exit;
				}
			}
			port_flag = 1;
			break;
		case 'e':
			poe_option = get_all_mod_port_info;
			all_modules = 1;
			all_ports = 1;
			port_flag = 1;
			mod_flag = 1;
			break;
		case 'i':
			init_flag = 1;
			break;
		case 'h':
			usage(program);
			ret = EXIT_SUCCESS;
			goto exit;
		default:
			usage(program);
			ret = EXIT_FAILURE;
			goto exit;
		}
	}
	if (optopt || optind != argc) {
		fprintf(stderr, "%s\n.", strerror(EINVAL));
		usage(program);
		ret = EXIT_FAILURE;
		goto exit;
	}
	ret = xgs_poe_module_get_modules(xpoeh, &mod_ids, &mod_count);
	if (ret) {
		if (errno == ENODEV && init_flag) {
			ret = EXIT_SUCCESS;
			goto exit;
		}
		fprintf(stderr, "Unable to get module list: %s\n", strerror(errno));
		goto exit;
	}
	if (!mod_count) {
		fprintf(stderr, "No PoE capable modules found: %s\n", strerror(ENODEV));
		ret = EXIT_FAILURE;
		goto exit;
	}
	ret = xgs_poe_get_all_ports(xpoeh, &ports, &port_count);
	if (ret) {
		fprintf(stderr, "Unable to fetch port info: %s\n", strerror(errno));
		goto exit;
	}
	if (!port_count) {
		fprintf(stderr, "No PoE capable ports found: %s\n", strerror(ENODEV));
		ret = EXIT_FAILURE;
		goto exit;
	}
	if (init_flag) {
		ret = xgs_poe_init_default(xpoeh, ports, port_count);
		goto exit;
	}
	switch (poe_option) {
	case set_module_guard_band:
		if (port_flag) {
			fprintf(stderr, "Module and port operations are mutually exclusive: %s\n", strerror(EPERM));
			ret = EXIT_FAILURE;
			goto exit;
		} else if (all_modules) {
			fprintf(stderr, "Please provide a single module id: %s\n", strerror(EPERM));
			ret = EXIT_FAILURE;
			goto exit;
		} else {
			ret = xgs_poe_module_check_validity(mod_id, mod_ids, mod_count);
			if (ret) {
				fprintf(stderr, "%x: %s", mod_id, strerror(errno));
				goto exit;
			}
		}
		break;
	case set_port_priority:
	case set_port_power_control:
	case set_port_max_power:
	case set_port_max_power_mode:
		if (!port) {
			fprintf(stderr, "Error the -p option must be specified\n");
			ret = -1;
			goto exit;
		}
		if (mod_flag) {
			fprintf(stderr, "Module and port operations are mutually exclusive: %s\n", strerror(EPERM));
			ret = EXIT_FAILURE;
			goto exit;
		} else if (all_ports) {
			fprintf(stderr, "Please provide a single port id: %s\n", strerror(EINVAL));
			ret = EXIT_FAILURE;
			goto exit;
		} else {
			ret = xgs_poe_port_check_validity(port, ports, port_count);
			if (ret) {
				fprintf(stderr, "%s: %s\n", port, strerror(errno));
				goto exit;
			}
		}
		break;
	case get_port_info:
		if (mod_flag) {
			fprintf(stderr, "Module and port operations are mutually exclusive: %s\n", strerror(EPERM));
			ret = EXIT_FAILURE;
			goto exit;
		} else if (!all_ports) {
			ret = xgs_poe_port_check_validity(port, ports, port_count);
			if (ret) {
				fprintf(stderr, "%s: %s\n", port, strerror(errno));
				goto exit;
			}
		}
		break;
	case get_module_info:
		if (port_flag) {
			fprintf(stderr, "Module and port operations are mutually exclusive: %s\n", strerror(EPERM));
			ret = EXIT_FAILURE;
			goto exit;
		} else if (!all_modules) {
			ret = xgs_poe_module_check_validity(mod_id, mod_ids, mod_count);
			if (ret) {
				fprintf(stderr, "'%x': %s\n", mod_id, strerror(errno));
				goto exit;
			}
		}
		break;
	case get_all_mod_port_info:
		break;
	/* unsupported */
	default:
		ret = EXIT_FAILURE;
		goto exit;
	}
	switch (poe_option) {
	case set_module_guard_band:
		ret = xgs_poe_module_set_guard_band(xpoeh, mod_id, guard_band);
		if (ret) {
			fprintf(stderr, "Setting guard band for module '0x%x' failed: %s\n", mod_id, strerror(errno));
			goto exit;
		}
		break;
	case set_port_priority:
		ret = xgs_poe_port_set_priority(xpoeh, port, priority);
		if (ret) {
			fprintf(stderr, "Setting priority for port %s failed: %s\n", port, strerror(errno));
			goto exit;
		}
		break;
	case set_port_power_control:
		ret = xgs_poe_port_control(xpoeh, port, control);
		ret_errno = errno;
		if (ret) {
			fprintf(stderr, "Setting power state for port %s failed: %s\n", port, strerror(errno));
			if (control == OFF && ret_errno == EBUSY)
				fprintf(stderr, "Power OFF on port %s timed out\n", port);
			else if (control == RESET && ret_errno == ENOTSUP)
				fprintf(stderr, "RESET is unsupported on a port without a valid PD plugged in.\n");
			goto exit;
		}
		break;
	case set_port_max_power:
		ret = xgs_poe_port_set_power_limit(xpoeh, port, max_power);
		if (ret) {
			fprintf(stderr, "Setting power limit for port %s failed: %s\n", port, strerror(errno));
			goto exit;
		}
		break;
	case set_port_max_power_mode:
		ret = xgs_poe_port_set_power_mode(xpoeh, port, power_mode);
		if (ret) {
			fprintf(stderr, "Setting power mode for port %s failed: %s\n", port, strerror(errno));
			goto exit;
		}
		break;
	case get_port_info:
		if (all_ports) {
			ret = xgs_poe_port_print_info_all_ports(xpoeh);
			if (ret) {
				fprintf(stderr, "Failed to get info for all ports: %s\n.", strerror(errno));
				goto exit;
			}
		} else {
			ret = xgs_poe_port_print_info(xpoeh, port);
			if (ret) {
				fprintf(stderr, "Failed to get info for port %s: %s\n.", port, strerror(errno));
				goto exit;
			}
		}
		break;
	case get_module_info:
		if (all_modules) {
			ret = xgs_poe_module_print_info_all_modules(xpoeh);
			if (ret) {
				fprintf(stderr, "Failed to get info for all modules: %s\n", strerror(errno));
				goto exit;
			}
		} else {
			ret = xgs_poe_module_print_info(xpoeh, mod_id);
			if (ret) {
				fprintf(stderr, "Failed to get info for module %d: %s\n", mod_id, strerror(errno));
				goto exit;
			}
		}
		break;
	case get_all_mod_port_info:
		ret = xgs_poe_module_print_info_all_modules(xpoeh);
		ret |= xgs_poe_port_print_info_all_ports(xpoeh);
		if (ret) {
			fprintf(stderr, "Unable to fetch system info: %s\n", strerror(errno));
			goto exit;
		}
		break;
	/* unsupported */
	default:
		ret = EXIT_FAILURE;
		goto exit;
	}
exit:
	xgs_poe_close(xpoeh);
	return ret;
}
