## This document shows the steps for installing bootstrap images on Ubuntu OS.

### 1. (ONE TIME SETUP) Install Ubuntu 24.04 Server LTS

    Use `console=ttyS0,38400n8` during installation.


### 2. (ONE TIME SETUP) Change the grub config

    # Change the grub file
    sudo sed -i 's/^GRUB_CMDLINE_LINUX_DEFAULT=.*/GRUB_CMDLINE_LINUX_DEFAULT="console=ttyS0,38400n8 acpi_enforce_resources=lax amd_iommu=on iommu=pt"/' /etc/default/grub
    sudo update-grub


### 3. (ONE TIME SETUP) Install xgs-bsp dependencies

    sudo DEBIAN_FRONTEND=noninteractive apt-get install -y vim emacs tree htop net-tools minicom bc build-essential unzip bison flex \
    automake autoconf libtool device-tree-compiler libelf-dev i2c-tools libi2c-dev ncurses-dev \
    ipmitool lmbench fio p7zip-full libusb-dev lm-sensors ioport libncurses5-dev curl wget ethtool \
    libnuma-dev libmbim-utils nvme-cli net-tools pkg-config busybox colorized-logs nmap  autoconf-archive \
    tpm2-tools gpiod libgpiod-dev


### 4. (ONE TIME SETUP) Install module blacklist

    # Add the following drivers to blacklist to keep from loading on boot.
    echo 'blacklist mv_armada_drv' > /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist mv_cust' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist mv_nwa_host' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist mv_pport' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist rpc_provider' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist octeon_ep_vf' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf
    echo 'blacklist octeon_ep' >> /etc/modprobe.d/blacklist-incompatible-drivers.conf

    update-initramfs -u -k all
    sync;sync


### 5.  (ONE TIME SETUP) Reboot to load new blacklist

    reboot


### 6. (RERUN ON EVERY BOOTSTRAP UPDATE) Copy the debian tarball to DUT.

    scp xgs1ul80-*-ubuntu-sw-bundle_*.tar.gz <SYSTEM_HOSTNAME_OR_IP>:~/


### 7. (RERUN ON EVERY BOOTSTRAP UPDATE) Extract supplied tarball to ~/

    # ssh to DUT.
    # Extract supplied tarball to ~/
    cd ~/
    tar -xf ~/xgs1ul80-*-ubuntu-sw-bundle_*.tar.gz


### 8. (RERUN ON EVERY BOOTSTRAP UPDATE) Install xgs-bsp/xgs-host-drivers/xgs-npu-fw debian packages

    # Cleanup pre-existing packages, if any
    cd ~/
    dpkg -P xgs-bsp
    dpkg -P xgs-npu-fw
    dpkg -P xgs-host-drivers
    rm -rf /opt/sophos

    # Install packages. This takes several minutes 
    cd ~/xgs1ul80-*-ubuntu-sw-bundle/debs/
    dpkg -i ~/xgs1ul80-*-ubuntu-sw-bundle/xgs-debs/xgs-bsp_*.deb
    dpkg -i ~/xgs1ul80-*-ubuntu-sw-bundle/xgs-debs/xgs-npu-fw_*.deb
    dpkg -i ~/xgs1ul80-*-ubuntu-sw-bundle/xgs-debs/xgs-host-drivers_*.deb
    
    echo 'export PATH=/opt/sophos/bin:${PATH}' >> ~/.bashrc 
    
    source ~/.bashrc 

    # Delete tarball from ~/
    rm -rf ~/xgs1ul80-*-ubuntu-sw-bundle_*.tar.gz  


### 9. (RUN ON EVERY BOARD) Run xgs-host-startup.sh/xgs-pport-wait.sh

By the time script is finished, you will see pports available for use.

    cd ~/
    xgs-host-startup.sh
    xgs-pport-wait.sh


### 10. (RUN ON EVERY BOARD) Run VPD Class programming tool

Requirements for VPD Class programming tool:
    This tool shall only be executed after system assembly.
    The SMBIOS table needs to be programmed correctly. Refer to the Supply Chain Specification (SCS) for details.

    cd ~/
    /opt/sophos/odm/xgs-1ul-vpd-update
