/*
 * Copyright Sophos 2020
 */

#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <getopt.h>

#include "xgs_platform.h"
#include "xgs_sff.h"

#define BIT(bit) (1 << (bit))

uint8_t eeprom[XGS_SFF_EEPROM_CACHE_SIZE];

void usage(const char *program)
{
	printf("Usage: %s [options] device_num\n"
	       "\n"
	       "  -l           Use label instead of device_num.\n"
	       "  -t           Speed test info.\n"
	       "  -i           25G SERDES info.\n"
	       "  -h           Display this help information.\n"
	       , program);
}

const char *table41[] = {
	"Unknown or unspecified",
	"GBIC",
	"Module/connector soldered to motherboard (using SFF-8472)",
	"SFP/SFP+/SFP28 and later",
	"300 pin XBI",
	"XENPAK",
	"XFP",
	"XFF",
	"XFP-E",
	"XPAK",
	"X2",
	"DWDM-SFP/SFP+ (not using SFF-8472)",
	"QSFP (INF-8438)",
	"QSFP+ or later with SFF-8636 or SFF-8436 management interface (SFF-8436, SFF-8635, SFF-8665, SFF-8685 et al.)",
	"CXP or later",
	"Shielded Mini Multilane HD 4X",
	"Shielded Mini Multilane HD 8X",
	"QSFP28 or later with SFF-8636 management interface (SFF-8665 et al.)",
	"CXP2 (aka CXP28) or later",
	"CDFP (Style 1/Style2)",
	"Shielded Mini Multilane HD 4X Fanout Cable",
	"Shielded Mini Multilane HD 8X Fanout Cable",
	"CDFP (Style 3)",
	"microQSFP",
	"QSFP-DD Double Density 8X Pluggable Transceiver (INF-8628)",
	"OSFP 8X Pluggable Transceiver",
	"SFP-DD Double Density 2X Pluggable Transceiver",
	"DSFP Dual Small Form Factor Pluggable Transceiver",
	"x4 MiniLink/OcuLink",
	"x8 MiniLink",
	"QSFP+ or later with Common Management Interface Specification (CMIS)"
};

const char *table42_8472[] = {
	"Unspecified",
	"8B/10B",
	"4B/5B",
	"NRZ",
	"Manchester",
	"SONET Scrambled",
	"64B/66B",
	"256B/257B (transcoded FEC-enabled data)",
	"PAM4"
};

const char *table42_8436[] = {
	"Unspecified",
	"8B/10B",
	"4B/5B",
	"NRZ",
	"SONET Scrambled",
	"64B/66B",
	"Manchester",
	"256B/257B (transcoded FEC-enabled data)",
	"PAM4"
};

const char *table43[] = {
	"Unknown or unspecified",
	"SC (Subscriber Connector)",
	"Fibre Channel Style 1 copper connector",
	"Fibre Channel Style 2 copper connector",
	"BNC/TNC (Bayonet/Threaded Neill-Concelman)",
	"Fibre Channel coax headers",
	"Fiber Jack",
	"LC (Lucent Connector)",
	"MT-RJ (Mechanical Transfer - Registered Jack)",
	"MU (Multiple Optical)",
	"SG",
	"Optical Pigtail",
	"MPO 1x12 (Multifiber Parallel Optic)",
	"MPO 2x16",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"HSSDC II (High Speed Serial Data Connector)",
	"Copper pigtail",
	"RJ45 (Registered Jack)",
	"No separable connector",
	"MXC 2x16",
	"CS optical connector",
	"SN (previously Mini CS) optical connector",
	"MPO 2x12",
	"MPO 1x16"
};

const char *table44[] = {
	"Unspecified",
	"100G AOC (Active Optical Cable) or 25GAUI C2M AOC. Providing a worst BER of 5 × 10-5",
	"100GBASE-SR4 or 25GBASE-SR",
	"100GBASE-LR4 or 25GBASE-LR",
	"100GBASE-ER4 or 25GBASE-ER",
	"100GBASE-SR10",
	"100G CWDM4",
	"100G PSM4 Parallel SMF",
	"100G ACC (Active Copper Cable) or 25GAUI C2M ACC. Providing a worst BER of 5 × 10-5",
	"Obsolete (assigned before 100G CWDM4 MSA required FEC)",
	"Reserved",
	"100GBASE-CR4, 25GBASE-CR CA-25G-L or 50GBASE-CR2 with RS (Clause91) FEC",
	"25GBASE-CR CA-25G-S or 50GBASE-CR2 with BASE-R (Clause 74 Fire code) FEC",
	"25GBASE-CR CA-25G-N or 50GBASE-CR2 with no FEC",
	"10 Mb/s Single Pair Ethernet (802.3cg, Clause 146/147, 1000 m copper)",
	"Reserved",
	"40GBASE-ER4",
	"4 x 10GBASE-SR",
	"40G PSM4 Parallel SMF",
	"G959.1 profile P1I1-2D1 (10709 MBd, 2km, 1310 nm SM)",
	"G959.1 profile P1S1-2D2 (10709 MBd, 40km, 1550 nm SM)",
	"G959.1 profile P1L1-2D2 (10709 MBd, 80km, 1550 nm SM)",
	"10GBASE-T with SFI electrical interface",
	"100G CLR4",
	"100G AOC or 25GAUI C2M AOC. Providing a worst BER of 10-12 or below",
	"100G ACC or 25GAUI C2M ACC. Providing a worst BER of 10-12 or below",
	"100GE-DWDM2 (DWDM transceiver using 2 wavelengths on a 1550 nm DWDM grid with a reach up to 80 km)",
	"100G 1550nm WDM (4 wavelengths)",
	"10GBASE-T Short Reach (30 meters)",
	"5GBASE-T",
	"2.5GBASE-T",
	"40G SWDM4",
	"100G SWDM4",
	"100G PAM4 BiDi",
	"4WDM-10 MSA (10km version of 100G CWDM4 with same RS(528,514) FEC in host system)",
	"4WDM-20 MSA (20km version of 100GBASE-LR4 with RS(528,514) FEC in host system)",
	"4WDM-40 MSA (40km reach with APD receiver and RS(528,514) FEC in host system)",
	"100GBASE-DR (Clause 140), CAUI-4 (no FEC)",
	"100G-FR or 100GBASE-FR1 (Clause 140), CAUI-4 (no FEC)",
	"100G-LR or 100GBASE-LR1 (Clause 140), CAUI-4 (no FEC)",
	"100G-SR1 (P802.3db, Clause tbd), CAUI-4 (no FEC)",
	"100GBASE-SR1, 200GBASE-SR2 or 400GBASE-SR4 (P802.3db, Clause tbd)",
	"100GBASE-FR1 (P802.3cu, Clause 140)",
	"100GBASE-LR1 (P802.3cu, Clause 140)",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Active Copper Cable with 50GAUI, 100GAUI-2 or 200GAUI-4 C2M. Providing a worst BER of 10-6 or below",
	"Active Optical Cable with 50GAUI, 100GAUI-2 or 200GAUI-4 C2M. Providing a worst BER of 10-6 or below",
	"Active Copper Cable with 50GAUI, 100GAUI-2 or 200GAUI-4 C2M. Providing a worst BER of 2.6x10-4 for ACC, 10-5 for AUI, or below",
	"Active Optical Cable with 50GAUI, 100GAUI-2 or 200GAUI-4 C2M. Providing a worst BER of 2.6x10-4 for AOC, 10-5 for AUI, or below",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"Reserved",
	"100GBASE-CR1, 200GBASE-CR2 or 400GBASE-CR4 (P802.3ck, Clause 162)",
	"50GBASE-CR, 100GBASE-CR2, or 200GBASE-CR4",
	"50GBASE-SR, 100GBASE-SR2, or 200GBASE-SR4",
	"50GBASE-FR or 200GBASE-DR4",
	"200GBASE-FR4",
	"200G 1550 nm PSM4",
	"50GBASE-LR",
	"200GBASE-LR4",
	"400GBASE-DR4 (802.3, Clause 124), 100GAUI-1 C2M (Annex 120G)",
	"400GBASE-FR4 (802.3cu, Clause 151)",
	"400GBASE-LR4-6 (802.3cu, Clause 151)"
};

const char *table53b3[] = {
	"Infiniband Compliance 1X Copper Passive",
	"Infiniband Compliance 1X Copper Active",
	"Infiniband Compliance 1X LX",
	"Infiniband Compliance 1X SX",
	"10G Ethernet Compliance 10GBASE-SR",
	"10G Ethernet Compliance 10GBASE-LR",
	"10G Ethernet Compliance 10GBASE-LRM",
	"10G Ethernet Compliance 10GBASE-ER"
};

const char *table53b4[] = {
	"SONET Compliance OC-48, short reach",
	"SONET Compliance OC-48, intermediate reach",
	"SONET Compliance OC-48, long reach",
	"SONET Compliance SONET reach specifier bit 2",
	"SONET Compliance SONET reach specifier bit 1",
	"SONET Compliance OC-192, short reach",
	"ESCON SMF, 1310nm Laser",
	"ESCON MMF, 1310nm LED"
};

const char *table53b5[] = {
	"SONET Compliance OC-3, short reach",
	"SONET Compliance OC-3, single mode, intermediate reach",
	"SONET Compliance OC-3, single mode, long reach",
	"byte 5 bit 3 Reserved",
	"SONET Compliance OC-12, short reach",
	"SONET Compliance OC-12, single mode, intermediate reach",
	"SONET Compliance OC-12, single mode, long reach",
	"byte 5 bit 7 Reserved",
};

const char *table53b6[] = {
	"Ethernet Compliance 1000BASE-SX",
	"Ethernet Compliance 1000BASE-LX",
	"Ethernet Compliance 1000BASE-CX",
	"Ethernet Compliance 1000BASE-T",
	"Ethernet Compliance 100BASE-LX/LX10",
	"Ethernet Compliance 100BASE-FX",
	"Ethernet Compliance BASE-BX10",
	"Ethernet Compliance BASE-PX",
};

const char *table53b7[] = {
	"Fibre Channel Technology Electrical inter-enclosure (EL)",
	"Fibre Channel Technology Longwave laser (LC)",
	"Fibre Channel Technology Shortwave laser, linear Rx (SA)",
	"Fibre Channel Link Length medium distance (M)",
	"Fibre Channel Link Length long distance (L)",
	"Fibre Channel Link Length intermediate distance (I)",
	"Fibre Channel Link Length short distance (S)",
	"Fibre Channel Link Length very long distance (V)"
};

const char *table53b8[] = {
	"byte 8 bit 0 Reserved",
	"byte 8 bit 1 Reserved",
	"SFP+ Cable Technology Passive Cable",
	"SFP+ Cable Technology Active Cable",
	"Fibre Channel Technology Longwave laser (LL)",
	"Fibre Channel Technology Shortwave laser with OFC (SL)",
	"Fibre Channel Technology Shortwave laser w/o OFC (SN)",
	"Fibre Channel Technology Electrical intra-enclosure (EL)"
};

const char *table53b9[] = {
	"Fibre Channel Transmission Media Single Mode (SM)",
	"byte 9 bit 1 Reserved",
	"Fibre Channel Transmission Media Multimode, 50um (M5, M5E)",
	"Fibre Channel Transmission Media Multimode, 62.5um (M6)",
	"Fibre Channel Transmission Media Video Coax (TV)",
	"Fibre Channel Transmission Media Miniature Coax (MI)",
	"Fibre Channel Transmission Media Twisted Pair (TP)",
	"Fibre Channel Transmission Media Twin Axial Pair (TW)"
};

const char *table53b10[] = {
	"Fibre Channel Speed 100 MBytes/sec",
	"Fibre Channel Speed See byte 62 Fibre Channel Speed 2",
	"Fibre Channel Speed 200 MBytes/sec",
	"Fibre Channel Speed 3200 MBytes/sec",
	"Fibre Channel Speed 400 MBytes/sec",
	"Fibre Channel Speed 1600 MBytes/sec",
	"Fibre Channel Speed 800 MBytes/sec",
	"Fibre Channel Speed 1200 MBytes/sec"
};

const char *table53b62[] = {
	"Fibre Channel Speed 2 64 GFC",
	"byte 62 bit 1 Reserved",
	"byte 62 bit 2 Reserved",
	"byte 62 bit 3 Reserved",
	"byte 62 bit 4 Reserved",
	"byte 62 bit 5 Reserved",
	"byte 62 bit 6 Reserved",
	"byte 62 bit 7 Reserved",
};

const char *table31[] = {
	"Power Class 1 Module (1.5W max. Power consumption)",
	"Power Class 2 Module (2.0W max. Power consumption)",
	"Power Class 3 Module (2.5W max. Power consumption)",
	"Power Class 4 Module (3.5W max. Power consumption)"
};

const char *table37[] = {
	"850 nm VCSEL",
	"1310 nm VCSEL",
	"1550 nm VCSEL",
	"1310 nm FP",
	"1310 nm DFB",
	"1550 nm DFB",
	"1310 nm EML",
	"1550 nm EML",
	"Others",
	"1490 nm DFB",
	"Copper cable unequalized",
	"Copper cable passive equalized",
	"Copper cable, near and far end limiting active equalizers",
	"Copper cable, far end limiting active equalizers",
	"Copper cable, near end limiting active equalizers",
	"Copper cable, linear active equalizers"
};

const char *table33b131[] = {
	"10/40G Ethernet Compliance 40G Active Cable (XLPPI)",
	"10/40G Ethernet Compliance 40GBASE-LR4",
	"10/40G Ethernet Compliance 40GBASE-SR4",
	"10/40G Ethernet Compliance 40GBASE-CR4",
	"10/40G Ethernet Compliance 10GBASE-SR",
	"10/40G Ethernet Compliance 10GBASE-LR",
	"10/40G Ethernet Compliance 10GBASE-LRM",
	"10/40G Ethernet Compliance Extended Codes"
};

const char *table33b132[] = {
	"SONET Compliance OC 48 short reach",
	"SONET Compliance OC 48, intermediate reach",
	"SONET Compliance OC 48, long reach",
	"SONET Compliance 40G OTN (OTU3B/OTU3C)",
	"byte 132 bit 4 Reserved",
	"byte 132 bit 5 Reserved",
	"byte 132 bit 6 Reserved",
	"byte 132 bit 7 Reserved"
};

const char *table33b133[] = {
	"byte 133 bit 0 Reserved",
	"byte 133 bit 1 Reserved",
	"byte 133 bit 2 Reserved",
	"byte 133 bit 3 Reserved",
	"SAS/SATA compliance SAS 3.0G",
	"SAS/SATA compliance SAS 6.0G",
	"byte 133 bit 6 Reserved SAS",
	"byte 133 bit 7 Reserved SAS"
};

const char *table33b134[] = {
	"Gigabit Ethernet Compliance 1000BASE-SX",
	"Gigabit Ethernet Compliance 1000BASE-LX",
	"Gigabit Ethernet Compliance 1000BASE-CX",
	"Gigabit Ethernet Compliance 1000BASE-T",
	"byte 134 bit 4 Reserved",
	"byte 134 bit 5 Reserved",
	"byte 134 bit 6 Reserved",
	"byte 134 bit 7 Reserved"
};

const char *table33b135[] = {
	"Fibre Channel Transmitter Technology Electrical inter-enclosure (EL)",
	"Fibre Channel Transmitter Technology Longwave laser (LC)",
	"byte 135 bit 2 Reserved",
	"Fibre Channel link length Medium (M)",
	"Fibre Channel link length Long distance (L)",
	"Fibre Channel link length Intermediate distance (I)",
	"Fibre Channel link length Short distance (S)",
	"Fibre Channel link length Very long distance (V)"
};

const char *table33b136[] = {
	"byte 136 bit 0 Reserved",
	"byte 136 bit 1 Reserved",
	"byte 136 bit 2 Reserved",
	"byte 136 bit 3 Reserved",
	"Fibre Channel Transmitter Technology Longwave Laser (LL)",
	"Fibre Channel Transmitter TechnologyShortwave laser w OFC (SL)",
	"Fibre Channel Transmitter Technology Shortwave laser w/o OFC (SN)",
	"Fibre Channel Transmitter Technology Electrical intra-enclosure"
};

const char *table33b137[] = {
	"Fibre Channel transmission media Single Mode (SM)",
	"Fibre Channel transmission media Multi-mode 50um (OM3)",
	"Fibre Channel transmission media Multi-mode 50m (M5)",
	"Fibre Channel transmission media Multi-mode 62.5m (M6)",
	"Fibre Channel transmission media Video Coax (TV)",
	"Fibre Channel transmission media Miniature Coax (MI)",
	"Fibre Channel transmission media Shielded Twisted Pair (TP)",
	"Fibre Channel transmission media Twin Axial Pair (TW)"
};

const char *table33b138[] = {
	"Fibre Channel Speed 100 Mbytes/Sec",
	"byte 138 bit 1 Reserved",
	"Fibre Channel Speed 200 Mbytes/Sec",
	"byte 138 bit 3 Reserved",
	"Fibre Channel Speed 400 Mbytes/Sec",
	"Fibre Channel Speed 1600 Mbytes/Sec",
	"Fibre Channel Speed 800 Mbytes/Sec",
	"Fibre Channel Speed 1200 Mbytes/Sec",
};

static void print_sfp_tcc(int byte_num, int byte_val, const char **table)
{
	int i;

	if (!byte_val)
		return;
	printf("    byte %d 0x%2.2x\n", byte_num, byte_val);
	for (i = 0; i < 8; i++)
		if (byte_val & BIT(i))
			printf("        %s\n", table[i]);
}

static void print_sff_string(int byte_start, int byte_end, const char *name, uint8_t *cache)
{
	int i;
	char buf[256];

	memset(buf, 0, sizeof(buf));
	for (i = byte_start; i <= byte_end; i++)
		buf[i - byte_start] = cache[i];
	i = 254;
	while (i > 0) {
		if (buf[i] == ' ' || buf[i] == 0)
			buf[i] = 0;
		else
			i = 0;
		i--;
	}
	printf("    %s: %s\n", name, buf);
}

static void print_sfp_decode(int device_num, const char *label, uint8_t *cache)
{
	int index;
	int mi;
	float multiplier[4] = { 0.1, 1, 10, 100 };

	index = cache[2];
	if (index > 0x28)
		index = 0;
	printf("%s phy%d byte 2 0x%2.2x Media Connector %s\n", label, device_num, cache[2], table43[index]);
	index = cache[36];
	if (index > 0x49)
		index = 0;
	printf("%s phy%d Table 5-3 Tranceiver Compliance Codes\n", label, device_num);
	printf("    byte 36 0x%2.2x %s\n", cache[36], table44[index]);
	print_sfp_tcc(3, cache[3], table53b3);
	print_sfp_tcc(4, cache[4], table53b4);
	print_sfp_tcc(5, cache[5], table53b5);
	print_sfp_tcc(6, cache[6], table53b6);
	print_sfp_tcc(7, cache[7], table53b7);
	print_sfp_tcc(8, cache[8], table53b8);
	print_sfp_tcc(9, cache[9], table53b9);
	print_sfp_tcc(10, cache[10], table53b10);
	print_sfp_tcc(62, cache[62], table53b62);
	index = cache[11];
	if (index > 0x08)
		index = 0;
	printf("%s phy%d byte 11 0x%2.2x Encoding Mechanism %s\n", label, device_num, cache[11], table42_8472[index]);
	if (cache[12] == 0xff) {
		printf("%s phy%d Signaling Rate\n", label, device_num);
		printf("    byte 66 0x%2.2x Signaling Rate maximum %d MBd\n", cache[66], cache[66] * 250);
		printf("    byte 67 0x%2.2x Signaling Rate minimum %d MBd\n", cache[67], cache[67] * 250);
	} else {
		printf("%s phy%d byte 12 0x%2.2x Signaling Rate nominal %d MBd\n", label, device_num, cache[12], cache[12] * 100);
	}
	/* look at the SFP+ cable technology indicators */
	if (cache[8] & 0xc) {
		// for copper assemblies
		if (cache[14])
			printf("%s phy%d byte 14 0x%2.2x Copper Cable Attenuation at 12.9 GHz %d dB\n", label, device_num, cache[14], cache[14]);
		if (cache[15])
			printf("%s phy%d byte 15 0x%2.2x Copper Cable Attenuation at 25.78 GHz %d dB\n", label, device_num, cache[15], cache[15]);
		if (cache[18])
			printf("%s phy%d byte 18 0x%2.2x Link Length (Active or Copper) %d m\n", label, device_num, cache[18], cache[18]);
		if (cache[19]) {
			mi = cache[19] >> 6;
			printf("%s phy%d byte 19 0x%2.2x Link Length (Active or Copper) %f m\n", label, device_num, cache[19], (cache[19] & 0x3f) * multiplier[mi]);
		}
	} else {
		// for optical assemblies
		if (cache[14])
			printf("%s phy%d byte 14 0x%2.2x Link Length (single mode) %d km\n", label, device_num, cache[14], cache[14]);
		if (cache[15])
			printf("%s phy%d byte 15 0x%2.2x Link Length (single mode) %d m\n", label, device_num, cache[15], cache[15] * 100);
		if (cache[16])
			printf("%s phy%d byte 16 0x%2.2x Link Length (50 um, OM2) %d m\n", label, device_num, cache[16], cache[16] * 10);
		if (cache[17])
			printf("%s phy%d byte 17 0x%2.2x Link Length (62.5 um, OM1) %d m\n", label, device_num, cache[17], cache[17] * 10);
		if (cache[18])
			printf("%s phy%d byte 18 0x%2.2x Link Length (50 um, OM4) %d m\n", label, device_num, cache[18], cache[18] * 10);
		if (cache[19])
			printf("%s phy%d byte 19 0x%2.2x Link Length (50 um, OM3) %d m\n", label, device_num, cache[19], cache[19] * 10);
	}
	printf("%s phy%d Vendor Fields\n", label, device_num);
	print_sff_string(20, 35, "Vendor Name", cache);
	printf("    Vendor OUI: %2.2x.%2.2x.%2.2x\n", cache[37], cache[38], cache[39]);
	print_sff_string(40, 55, "Vendor PN", cache);
	print_sff_string(56, 59, "Vendor Rev", cache);
	print_sff_string(68, 83, "Vendor SN", cache);
	print_sff_string(84, 91, "Vendor Date Code", cache);
	printf("%s phy%d byte 92 0x%2.2x Diagnostic Monitoring ", label, device_num, cache[92]);
	if (cache[19] & BIT(6)) {
		printf("supported ");
		if (cache[19] & BIT(5))
			printf("internally calibrated\n");
		else
			printf("externally calibrated\n");
	} else {
		printf("not supported\n");
	}
}

static void print_qsfp_decode(int device_num, const char *label, uint8_t *cache)
{
	int index;

	index = cache[129] >> 6;
	printf("%s phy%d byte 129 0x%2.2x %s\n", label, device_num, cache[129], table31[index]);
	index = cache[130];
	if (index > 0x28)
		index = 0;
	printf("%s phy%d byte 130 0x%2.2x Media Connector %s\n", label, device_num, cache[130], table43[index]);
	index = cache[192];
	if (index > 0x49)
		index = 0;
	printf("%s phy%d Table 33 Compliance Codes\n", label, device_num);
	printf("    byte 192 0x%2.2x %s\n", cache[192], table44[index]);
	print_sfp_tcc(131, cache[131], table33b131);
	print_sfp_tcc(132, cache[132], table33b132);
	print_sfp_tcc(133, cache[133], table33b133);
	print_sfp_tcc(134, cache[134], table33b134);
	print_sfp_tcc(135, cache[135], table33b135);
	print_sfp_tcc(136, cache[136], table33b136);
	print_sfp_tcc(137, cache[137], table33b137);
	print_sfp_tcc(138, cache[138], table33b138);
	index = cache[139];
	if (index > 0x08)
		index = 0;
	printf("%s phy%d byte 139 0x%2.2x Encoding Mechanism %s\n", label, device_num, cache[139], table42_8436[index]);
	printf("%s phy%d byte 140 0x%2.2x SBit Rate nominal %d MBs\n", label, device_num, cache[140], cache[140] * 100);
	if (cache[142])
		printf("%s phy%d byte 142 0x%2.2x Link Length (single mode) %d km\n", label, device_num, cache[142], cache[142]);
	if (cache[143])
		printf("%s phy%d byte 143 0x%2.2x Link Length (OM3) %d m\n", label, device_num, cache[143], cache[143] * 2);
	if (cache[144])
		printf("%s phy%d byte 144 0x%2.2x Link Length (OM2) %d m\n", label, device_num, cache[144], cache[144]);
	if (cache[145])
		printf("%s phy%d byte 145 0x%2.2x Link Length (OM1) %d m\n", label, device_num, cache[145], cache[145]);
	if (cache[146])
		printf("%s phy%d byte 146 0x%2.2x Link Length (Copper or active cable) %d m\n", label, device_num, cache[146], cache[146]);
	printf("%s phy%d byte 147 0x%2.2x Device Technology\n", label, device_num, cache[147]);
	if (cache[147] & BIT(0))
		printf("    Transmitter tunable\n");
	else
		printf("    Transmitter not tunable\n");
	if (cache[147] & BIT(1))
		printf("    APD detector\n");
	else
		printf("    Pin detector\n");
	if (cache[147] & BIT(2))
		printf("    Cooled transmitter device\n");
	else
		printf("    Uncooled transmitter device\n");
	if (cache[147] & BIT(3))
		printf("    Active wavelength control\n");
	else
		printf("    No wavelength control\n");
	index = cache[147] >> 4;
	printf("    %s\n", table37[index]);
	printf("%s phy%d Vendor Fields\n", label, device_num);
	print_sff_string(148, 163, "Vendor Name", cache);
	printf("    Vendor OUI: %2.2x.%2.2x.%2.2x\n", cache[165], cache[166], cache[167]);
	print_sff_string(168, 183, "Vendor PN", cache);
	print_sff_string(184, 185, "Vendor Rev", cache);
	print_sff_string(196, 211, "Vendor SN", cache);
	print_sff_string(212, 219, "Vendor Date Code", cache);
	if (cache[137] & 0xf0) {
		// for copper assemblies
		if (cache[186])
			printf("%s phy%d byte 186 0x%2.2x Copper Cable Attenuation at 2.5 GHz %d dB\n", label, device_num, cache[186], cache[186]);
		if (cache[187])
			printf("%s phy%d byte 187 0x%2.2x Copper Cable Attenuation at 5.0 GHz %d dB\n", label, device_num, cache[187], cache[187]);
	} else {
		// for optical assemblies
		index = cache[187] + (cache[186] << 8);
		if (index)
			printf("%s phy%d bytes 186-187 0x%4.4x Wavelength %f nm\n", label, device_num, index, index / 20.0);
		index = cache[189] + (cache[188] << 8);
		if (index)
			printf("%s phy%d bytes 188-189 0x%4.4x Wavelength Tolerance %f nm\n", label, device_num, index, index / 200.0);
	}
	printf("%s phy%d byte 192 0x%2.2x Option Values\n", label, device_num, cache[192]);
	printf("%s phy%d byte 193 0x%2.2x Option Values\n", label, device_num, cache[193]);
	printf("%s phy%d byte 194 0x%2.2x Option Values\n", label, device_num, cache[194]);
	printf("%s phy%d byte 195 0x%2.2x Option Values\n", label, device_num, cache[195]);
}

static int print_sff_decode(int device_num, const char *label, int present, uint8_t *cache)
{
	int rc = 0;
	int type_index;

	if (!present) {
		printf("port %s phy%d is not present.\n", label, device_num);
		rc = 0;
		goto exit;
	}
	type_index = cache[0];
	if (type_index > 0x1e)
		type_index = 0;
	printf("%s phy%d byte 0 0x%2.2x %s\n", label, device_num, cache[0], table41[type_index]);
	if (cache[0] == 0x3)
		print_sfp_decode(device_num, label, cache);
	else if (cache[0] == 0x0c || cache[0] == 0x0d || cache[0] == 0x11)
		print_qsfp_decode(device_num, label, cache);

	rc = 0;
exit:
	return rc;
}

static int print_sff_test_info(struct xgs_plt_handle *xph, int device_num, const char *label, int present, uint8_t *cache)
{
	int rc = 0;
	int dac = 0;
	int baset = 0;
	int optic = 0;
	int optic_1g = 0;
	int optic_10g = 0;
	int optic_25g = 0;
	int eth;
	int lanes;
	int i;
	int first = 1;
	const char *me;
	const char *sff;
	const char *type;
	const char *eths;
	char key[128];
	uint32_t supported_mask = 0;
	static const char * const supported[] = { "1000on", "1000off", "10000on", "10000off", "25000on", "25000off",
						  "40000on", "40000off", "50000on", "50000off", "100000on", "100000off" };

	me = xgs_plt_get_me(xph);
	snprintf(key, sizeof(key), "phy%d.sff", device_num);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		printf("port %s phy%d is not an SFF port.\n", label, device_num);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.type", device_num);
	type = xgs_plt_me_get(xph, key);
	if (!type) {
		printf("port %s phy%d error reading type.\n", label, device_num);
		rc = -1;
		goto exit;
	}
	if (!present) {
		printf("port %s phy%d is not present.\n", label, device_num);
		rc = 0;
		goto exit;
	}
	if (cache[0] == 0x3) {
		/* SFP/SFP+/SFP28 */
		if (!strncmp((const char *)&cache[20], "TIMBERCON", 9))
			dac = 1;
		if (cache[2] == 33)
			dac = 1;
		if (cache[36] == 11 || cache[36] == 12 || cache[36] == 13)
			dac = 1;
		if (cache[8] & BIT(2))
			dac = 1;
		if (cache[2] == 7)
			optic = 1;
		if (cache[36] == 1 || cache[36] == 2 || cache[36] == 3 || cache[36] == 4) {
			optic = 1;
			optic_25g = 1;
		}
		if (cache[3] & 0xf0) {
			optic = 1;
			optic_10g = 1;
		}
		if (cache[6] & 0x03) {
			optic = 1;
			optic_1g = 1;
		}
		if (cache[6] & 0x04)
			dac = 1;
		if (cache[6] & 0x08)
			baset = 1;
	} else if (cache[0] == 0x0c || cache[0] == 0x0d || cache[0] == 0x11) {
		/* QSFP/QSFP28 */
		if (!strncmp((const char *)&cache[148], "TIMBERCON", 9))
			dac = 1;
		if (cache[130] == 33)
			dac = 1;
		if (cache[192] == 11 || cache[192] == 12 || cache[192] == 13)
			dac = 1;
		if (cache[131] & 0x08)
			dac = 1;
		if (cache[134] & 0x04)
			dac = 1;
		if (cache[130] == 7)
			optic = 1;
		if (cache[192] == 1 || cache[192] == 2 || cache[192] == 3 || cache[192] == 4 || cache[192] == 7) {
			optic = 1;
			optic_25g = 1;
		}
		if (cache[131] & 0x77) {
			optic = 1;
			optic_10g = 1;
		}
		if (cache[134] & 0x03) {
			optic = 1;
			optic_1g = 1;
		}
		if (cache[134] & 0x08)
			baset = 1;
	} else {
		printf("port %s phy%d unknown SFF type.\n", label, device_num);
		rc = -1;
		goto exit;
	}
	if ((optic + dac > 1) || (optic + baset > 1)) {
		printf("port %s phy%d bad decode as more than 1 of optic, DAC or BaseT.\n", label, device_num);
		print_sff_decode(device_num, label, present, cache);
		rc = -1;
		goto exit;
	}
	if (optic + dac + baset == 0) {
		printf("port %s phy%d bad decode as unknown.\n", label, device_num);
		print_sff_decode(device_num, label, present, cache);
		rc = -1;
		goto exit;
	}
	if (optic && !(optic_1g || optic_10g || optic_25g)) {
		printf("port %s phy%d bad decode as optic with no speed.\n", label, device_num);
		print_sff_decode(device_num, label, present, cache);
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "%s.phy%d.eth", me, device_num);
	eths = xgs_plt_get(xph, key);
	if (!eths) {
		printf("port %s phy%d bad read of eth.\n", label, device_num);
		rc = -1;
		goto exit;
	}
	sscanf(eths, "%i", &eth);
	snprintf(key, sizeof(key), "%s.eth%d.lanes", me, eth);
	rc = xgs_plt_get_int(xph, key, &lanes);
	if (rc < 0)
		goto exit;
	if (baset && lanes == 1)
		supported_mask |= BIT(0) | BIT(1); // 1000on, 1000off
	if (dac && lanes == 1)
		supported_mask |= BIT(0) | BIT(1); // 1000on, 1000off
	if (dac && lanes == 1 && (!strcmp(type, "SFP+") || !strcmp(type, "QSFP")))
		supported_mask |= BIT(2) | BIT(3); // 10000on, 10000off
	if (dac && lanes == 1 && (!strcmp(type, "SFP28") || !strcmp(type, "QSFP28")))
		supported_mask |= BIT(2) | BIT(3) | BIT(4) | BIT(5); // 10000on, 10000off, 25000on, 25000off
	if (dac && lanes == 2)
		supported_mask |= BIT(8) | BIT(9); // 50000on, 50000off
	if (dac && lanes == 4)
		supported_mask |= BIT(7); // 40000off
	if (dac && lanes == 4 && !strcmp(type, "QSFP28"))
		supported_mask |= BIT(10) | BIT(11); // 100000on, 100000off
	if (optic_1g && lanes == 1)
		supported_mask |= BIT(0) | BIT(1); // 1000on, 1000off
	if (optic_10g && lanes == 1)
		supported_mask |= BIT(3); // 10000off
	if (optic_10g && lanes == 4)
		supported_mask |= BIT(7); // 40000off
	if (optic_25g && lanes == 1)
		supported_mask |= BIT(5); // 25000off
	if (optic_25g && lanes == 2)
		supported_mask |= BIT(9); // 50000off
	if (optic_25g && lanes == 4)
		supported_mask |= BIT(11); // 100000off
	printf("port %s phy%d supported ", label, device_num);
	for (i = 0; i < 12; i++) {
		if (supported_mask & BIT(i)) {
			if (!first)
				printf(", ");
			printf("%s", supported[i]);
			first = 0;
		}
	}
	printf("\n");

	rc = 0;
exit:
	return rc;
}

static int print_sff_25g_info(struct xgs_plt_handle *xph, int device_num, const char *label, int present, uint8_t *cache)
{
	int rc = 0;
	char key[128];
	const char *mes;
	const char *sff;
	const char *type;

	snprintf(key, sizeof(key), "phy%d.sff", device_num);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		printf("port %s phy%d Error not SFF port\n", label, device_num);
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.type", device_num);
	type = xgs_plt_me_get(xph, key);
	if (!type) {
		printf("port %s phy%d Error getting type\n", label, device_num);
		rc = -1;
		errno = EINVAL;
		goto exit;
	}
	if (strcmp(type, "SFP28") && strcmp(type, "QSFP28")) {
		printf("port %s phy%d is not 25G capable\n", label, device_num);
		rc = 0;
		goto exit;
	}
	mes = xgs_sff_25g_defaults(device_num, label, present, cache);
	if (!mes) {
		printf("port %s phy%d 25G Error determining 25G defaults\n", label, device_num);
		rc = -1;
		goto exit;
	}
	printf("%s\n", mes);
exit:
	return rc;
}

int main(int argc, char *argv[])
{
	int rc;
	struct xgs_plt_handle *xph = NULL;
	int device_num;
	int present;
	int label_opt = 0;
	int test_opt = 0;
	int info_opt = 0;
	const char *label;
	const char *sff;
	char key[128];
	const char *program = argv[0];
	int c;
	int longindex;
	struct option options[] = {
		{ "label",        0, NULL, 'l' },
		{ "test",         0, NULL, 't' },
		{ "info",         0, NULL, 'i' },
		{ "help",         0, NULL, 'h' },
	};

	while ((c = getopt_long(argc, argv, "ltih", options, &longindex)) != -1) {
		switch (c) {
		case 'l':
			label_opt = 1;
			break;
		case 't':
			test_opt = 1;
			break;
		case 'i':
			info_opt = 1;
			break;
		case 'h':
			usage(argv[0]);
			rc = 0;
			goto exit;
		default:
			usage(argv[0]);
			rc = -1;
			goto exit;
		}
	}
	argc -= optind - 1;
	argv += optind - 1;

	if (test_opt && info_opt) {
		fprintf(stderr, "%s: You can only have one of -t or -i\n", program);
		rc = -1;
		goto exit;
	}
	if (argc < 2) {
		fprintf(stderr, "%s: Too few arguments specified\n", program);
		rc = -1;
		goto exit;
	}

	if (argc > 2) {
		fprintf(stderr, "%s: Too many arguments specified\n", program);
		rc = -1;
		goto exit;
	}
	xph = xgs_plt_open(O_RDONLY);
	if (!xph) {
		fprintf(stderr, "Error opening platform database. %s\n", strerror(errno));
		rc = -1;
		goto exit;
	}
	if (label_opt) {
		rc = xgs_plt_find_phy_from_label(xph, argv[1], &device_num);
		if (rc < 0) {
			fprintf(stderr, "Error with label %s lookup. %s.\n", argv[1], strerror(errno));
			rc = -1;
			goto exit;
		}
	} else {
		device_num = strtol(argv[1], NULL, 0);
	}
	snprintf(key, sizeof(key), "phy%d.label", device_num);
	label = xgs_plt_me_get(xph, key);
	if (!label) {
		fprintf(stderr, "Error getting label for phy%d. %s\n", device_num, strerror(errno));
		rc = -1;
		goto exit;
	}
	snprintf(key, sizeof(key), "phy%d.sff", device_num);
	sff = xgs_plt_me_get(xph, key);
	if (!sff) {
		printf("port %s phy%d is not an SFF port.\n", label, device_num);
		rc = -1;
		goto exit;
	}
	rc = xgs_sff_read_cache_file(device_num, &present, eeprom);
	if (rc < 0) {
		fprintf(stderr, "Error with xgs_sff_read_cache_file. %s\n", strerror(errno));
		goto exit;
	}

	if (test_opt) {
		rc = print_sff_test_info(xph, device_num, label, present, eeprom);
		if (rc < 0) {
			fprintf(stderr, "Error with print_sff_test_info. %s\n", strerror(errno));
			goto exit;
		}
	} else if (info_opt) {
		rc = print_sff_25g_info(xph, device_num, label, present, eeprom);
		if (rc < 0) {
			fprintf(stderr, "Error with print_sff_25g_info. %s\n", strerror(errno));
			goto exit;
		}
	} else {
		rc = print_sff_decode(device_num, label, present, eeprom);
		if (rc < 0) {
			fprintf(stderr, "Error with print_sff_decode. %s\n", strerror(errno));
			goto exit;
		}
	}
exit:
	if (xph)
		xgs_plt_close(xph);
	if (rc < 0)
		exit(EXIT_FAILURE);
	exit(EXIT_SUCCESS);
}
