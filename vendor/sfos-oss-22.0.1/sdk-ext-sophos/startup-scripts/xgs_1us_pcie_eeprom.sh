#!/bin/bash 

# This programs the preselects for the PCIe on the 1US only

#addresses
CTRL_ADR=0x87E0C0000180
DATA_ADR=0x87E0C0000188

#commands 
WREN=0x206000000
WRITE=0x202000000
READ=0x203000000

#Overrides default value in PCIEEP0_CFG544
#Only enable P4 in preset mask 
PRESET_DATA=0x9da108a800001021

#clear data register
txcsr $DATA_ADR 0

#issue read command 
txcsr $CTRL_ADR $READ

#print read data (should match PRESET_DATA)
ret=$(txcsr $DATA_ADR | cut -d':' -f2- | cut -d'[' -f2- | rev | cut -d']' -f2- | rev)
echo $ret

if [ $ret = "0x9da108a800001021" ]; then
	echo "PCIe EEPROM Already Programmed"
	exit 0
else
	echo "PCIe EEPROM Not Programmed"
	echo "Changes will take effect on next system reboot"
	
	#issue write enable command to flash
	txcsr $CTRL_ADR $WREN

	#set data we want to write to eeprom
	txcsr $DATA_ADR $PRESET_DATA
	
	#issue write command 
	txcsr $CTRL_ADR $WRITE

	sleep 1

	#clear data register
	txcsr $DATA_ADR 0

	#issue read command 
	txcsr $CTRL_ADR $READ

	#print read data (should match PRESET_DATA)
	ret=$(txcsr $DATA_ADR | cut -d':' -f2- | cut -d'[' -f2- | rev | cut -d']' -f2- | rev)
	echo $ret
	
	if [ $ret = "0x9da108a800001021" ]; then
		echo "PCIe EEPROM EEPROM Programming Successful"
		exit 0
	else
		echo "PCIe EEPROM Programming Failed!\n"
		exit 0
	fi
fi
