## This document shows the steps for installing bootstrap images on Ubuntu OS.

### 1. (ONE TIME SETUP) Install Ubuntu 22.04 Server LTS

    Use `console=ttyS4,38400n8` during installation.


### 2. (RERUN ON EVERY BOOTSTRAP UPDATE) Copy the debian tarball to DUT.

    scp xgs1us80-*-ubuntu-sw-bundle_*.tar.gz <SYSTEM_HOSTNAME_OR_IP>:~/


### 3. (RERUN ON EVERY BOOTSTRAP UPDATE) Extract supplied tarball to ~/

    # ssh to DUT.
    # Extract supplied tarball to ~/
    cd ~/
    tar -xf ~/xgs1us80-*-ubuntu-sw-bundle_*.tar.gz


### 4. (RERUN ON EVERY BOOTSTRAP UPDATE) Install Intel RDK compatible kernel (6.6.49)

    # Install packages
    dpkg -i ~/xgs1us80-*-ubuntu-sw-bundle/debs/linux*.deb


### 5. (RERUN ON EVERY BOOTSTRAP UPDATE) Change the grub config

    # Change the grub file
    sudo sed -i 's/^GRUB_DEFAULT=.*/GRUB_DEFAULT="Advanced options for Ubuntu>Ubuntu, with Linux 6.6.49"/' /etc/default/grub
    
    # Capture the output of nproc --all and change isolcpus based on it.
    NUM_PROCS=$(nproc --all)
    if (( NUM_PROCS == 16 )); then
        sudo sed -i 's/^GRUB_CMDLINE_LINUX_DEFAULT=.*/GRUB_CMDLINE_LINUX_DEFAULT="console=ttyS4,38400n8 intel_iommu=on iommu=pt isolcpus=12-15"/' /etc/default/grub
    elif (( NUM_PROCS == 20 )); then
        sudo sed -i 's/^GRUB_CMDLINE_LINUX_DEFAULT=.*/GRUB_CMDLINE_LINUX_DEFAULT="console=ttyS4,38400n8 intel_iommu=on iommu=pt isolcpus=16-19"/' /etc/default/grub
    elif  (( NUM_PROCS == 24 )); then
        sudo sed -i 's/^GRUB_CMDLINE_LINUX_DEFAULT=.*/GRUB_CMDLINE_LINUX_DEFAULT="console=ttyS4,38400n8 intel_iommu=on iommu=pt isolcpus=20-23"/' /etc/default/grub
    fi
    
    sudo update-grub


### 6. (RERUN ON EVERY BOOTSTRAP UPDATE) Install module blacklist

    # Add the following drivers to blacklist to keep from loading on boot.
    echo 'blacklist ice_sw' > /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist ice_sw_ae' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist ies' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist adk_netd' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist intel_qat' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf

    update-initramfs -u -k all
    sync;sync


### 7. (RERUN ON EVERY BOOTSTRAP UPDATE) Install xgs-bsp dependencies

    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y vim emacs tree htop net-tools bc build-essential unzip bison flex automake autoconf \
    libtool device-tree-compiler libelf-dev i2c-tools libi2c-dev ncurses-dev ipmitool lmbench fio p7zip-full \
    libusb-dev lm-sensors ioport libncurses5-dev curl wget ethtool libnuma-dev libmbim-utils net-tools \
    pkg-config busybox colorized-logs nmap autoconf-archive meson ninja-build libnl-3-dev libnl-genl-3-dev \
    liblttng-ust-dev libboost-dev libthrift-dev cmake libssl-dev python-is-python3 libpcap-dev gpiod libgpiod-dev libnl-route-3-dev


### 8.  (RERUN ON EVERY BOOTSTRAP UPDATE) Reboot to load new blacklist and kernel

    reboot


### 9. (RERUN ON EVERY BOOTSTRAP UPDATE) Install xgs-bsp/xgs-gr-drivers/xgs-gr-fw/xgs-gr-datapath debian packages

    # Cleanup pre-existing packages, if any
    cd ~/
    dpkg -P xgs-bsp
    dpkg -P xgs-gr-fw
    dpkg -P xgs-gr-drivers
    dpkg -P xgs-gr-datapath
    rm -rf /opt/sophos
    rm -rf /etc/sophos

    # Install packages. This takes several minutes 
    cd ~/xgs1us80-*-ubuntu-sw-bundle/debs/
    dpkg -i ~/xgs1us80-*-ubuntu-sw-bundle/debs/xgs-bsp_*.deb
    dpkg -i ~/xgs1us80-*-ubuntu-sw-bundle/debs/xgs-gr-fw_*.deb
    dpkg -i ~/xgs1us80-*-ubuntu-sw-bundle/debs/xgs-gr-drivers_*.deb
    tar -xf ~/xgs1us80-*-ubuntu-sw-bundle/debs/xgs-gr-datapath-deb*.tar.gz
    sudo apt install ~/xgs1us80-*-ubuntu-sw-bundle/debs/xgs-gr-datapath*.deb
    
    echo 'export PATH=/opt/sophos/bin:${PATH}' >> ~/.bashrc 
    
    source ~/.bashrc 

    # Delete tarball from ~/
    rm -rf ~/xgs1us80-*-ubuntu-sw-bundle_*.tar.gz  


### 10. (RUN ON EVERY BOARD) Create the VPD file and program the EEPROM

    # Craft vpd.txt using LABEL information.
    # DO NOT JUST COPY AND PASTE THESE LINES AS-IS. Fill in label information.
    echo "assembly.partno=AMDA0004-0002"       > /tmp/vpd.txt
    echo "assembly.revision=01"               >> /tmp/vpd.txt
    echo "assembly.serial=25350023"           >> /tmp/vpd.txt
    echo "assembly.vendor=LAA"                >> /tmp/vpd.txt
    echo "eth.mac=a8:91:62:30:00:f7"          >> /tmp/vpd.txt
    echo "eth.macs=13"                        >> /tmp/vpd.txt

    # Create vpd.bin
    xgs-platform-init -m /tmp/vpd.txt -d /tmp/vpd.bin

    # Use i2cdetect to find out which bus has the EEPROM under it.
    # On our boards, it was on bus 0 - address 0x57
    i2cdetect -y 0
    i2cdetect -y 1

    # Clear the VPD EEPROM write-protect via the i3c CPLD regsiter write. MISC_CTRL 0x8 bit 31 -> CPU_EEPROM_WP (read/write) default=1
    xgs-platform-init -m /opt/sophos/plt/AMDA0004-0001R00.txt
    modprobe i3c_rdk
    misc_ctrl_val=$(xgs-cpld_x86 0x8)
    echo $misc_ctrl_val
    if [[ "$misc_ctrl_val" =~ ^(0x|0X)?[[:xdigit:]]{1,8}$ ]]; then
        xgs-cpld_x86 0x8 $(( misc_ctrl_val & 0x7FFFFFFF ))
        echo $(xgs-cpld_x86 0x8)
    else
        echo "Error: $misc_ctrl_val is not a valid hex value. Failed to clear CPU_EEPROM_WP!"
    fi

    # Program vpd.bin
    xgs-eeprom -b0 -d0x57 -p1 -w /tmp/vpd.bin

    # Verify programming
    xgs-eeprom -t0:0x57
    echo $?

    i2cdump -y 0 0x57  # Dump EEPROM contents
    
    # Reboot is required after VPD is programmed.
    reboot


### 11. (RUN ON EVERY BOARD) Run xgs-host-startup.sh/xgs-pport-wait.sh

This script loads all drivers, sets up ies, lma, nicfwd.  
By the time script is finished, you will see pports available for use.

    cd ~/
    xgs-host-startup.sh
    xgs-pport-wait.sh


### 12. (RUN ON EVERY BOARD) Run VPD Class programming tool

Requirements for VPD Class programming tool:
    This tool shall only be executed after system assembly.
    The SMBIOS table needs to be programmed correctly. Refer to the Supply Chain Specification (SCS) for details.

    cd ~/
    /opt/sophos/odm/xgs-1us-vpd-update
    
    # Note: You will see an error from this tool if you run it on AMDA0004-0001 system.
