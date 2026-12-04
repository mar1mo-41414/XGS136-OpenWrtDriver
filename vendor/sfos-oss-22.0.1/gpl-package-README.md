# High level description
This package only comes with GPL content. The final product will contain additional tools/binaries that
are not able to be re-created with this package alone.

## General build notes:
#### Available platforms for use in scripts/ci/compile.sh:
    custom_dt1-sophos-assembla
    custom_dt2_116-sophos-assembla
    custom_dt2_136-sophos-assembla
    custom_1us-sophos-assembla
    custom_1ul-sophos-assembla
    custom_2u-sophos-assembla

# Toolchain
Building these components requires the GCC toolchain, which can be obtained freely at https://gcc.gnu.org/
Please download and uncompress the toolchain to directory called 'toolchain-uncompressed'

## NPU U-boot
### Build instructions
    cd sdk-ext-sophos 
    export CROSS_COMPILE="$PWD/../toolchain-uncompressed/bin/aarch64-marvell-linux-gnu-" 
    scripts/ci/compile.sh custom_dt1-sophos-assembla -b 
    # Build output will be in custom_<NPU>-sophos-assembla-devel-output/images

## NPU Linux Kernel
### Build instructions
    cd sdk-ext-sophos 
    export CROSS_COMPILE="$PWD/../toolchain-uncompressed/bin/aarch64-marvell-linux-gnu-" 
    scripts/ci/compile.sh custom_dt1-sophos-assembla -p linux 
    # Build output will be in custom_<NPU>-sophos-assembla-devel-output/images/Image

## NPU Rootfs
Sophos uses what is called a "unified-rootfs" for the NPU. See <link> for details.
The unified-rootfs is altered during install time to match the type of NPU that is available to the system.

### Build instructions
    cd sdk-ext-sophos 
    export CROSS_COMPILE="$PWD/../toolchain-uncompressed/bin/aarch64-marvell-linux-gnu-" 
    export XGSBSP_LOC="$PWD/../custom_otx-sophos-assembla-devel-output/build/xgs-bsp-0"
    scripts/ci/compile.sh custom_1us-sophos-assembla -n1 
    scripts/ci/compile.sh custom_1ul-sophos-assembla -n1 
    scripts/ci/compile.sh custom_dt1-sophos-assembla -n1 
    # Create unified rootfs
    scripts/ci/build_unified_fs.sh ../custom_octeontx-sophos-assembla-devel-output/images/rootfs.tar ../custom_octeontx2-sophos-assembla-devel-output/images/rootfs.tar ../custom_armada-sophos-assembla-devel-output/images/rootfs.tar

## x86 host drivers
### Build instructions
It is advised to build the x86 host drivers on the DUT itself because there is a dependency on host drivers
and the DUT Kernel version.

    For the following sources, apply all patches that are in sdk-ext-sophos/patches/custom/common:
        pcie_ep_octeontx
        rpc_provider
        pport
        netagent
        custom_mod
        pcie_ep_armada
    
    Copy the sources to the following directories on the DUT:
        mkdir -p /opt/sophos/drivers
        cp -a pcie_ep_octeontx        /opt/sophos/drivers
        cp -a rpc_provider            /opt/sophos/drivers
        cp -a pport                   /opt/sophos/drivers
        cp -a netagent                /opt/sophos/drivers
        cp -a custom_mod              /opt/sophos/drivers
        cp -a pcie_ep_armada          /opt/sophos/drivers
        mkdir -p /opt/sophos/include
        cp -a pport/if_pport.h        /opt/sophos/include
        cp -a pport/pport.h           /opt/sophos/include
        cp -a pport/pportproc.h       /opt/sophos/include
        cp -a pport/port_tag.h        /opt/sophos/include
        cp -a pport/if_pport_uapi.h   /opt/sophos/include
        mkdir -p /opt/marvell/bin
        cp -a sdk-ext-pcie-ep/package/pcie_host_armada/armada_host_dpdk_app.sh    /opt/marvell/bin/
        cp -a sdk-ext-pcie-ep/package/pcie_host_armada/armada_host_setup.sh       /opt/marvell/bin/
    
    # Build/install the x86 drivers
        Kernel=$(uname -r)
        mkdir -p /lib/modules/$Kernel/extra
        DRV_DIR=/opt/sophos/drivers
        cd ${DRV_DIR} || exit

        export KBUILD_EXTRA_SYMBOLS="${DRV_DIR}/pport/Module.symvers"

        #############################################
        # Clean up existing object files in build dir
        #############################################
        echo ""
        echo "Cleaning up build directories ..."
        find ${DRV_DIR} -name *.o -exec rm {} +
        find ${DRV_DIR} -name *.ko -exec rm {} +

        #############################################
        # Build/Install pport host driver
        #############################################
        echo ""
        echo "Building mv_pport module ..."
        make -C pport || exit 1
        echo "Installing mv_pport module ..."
        install pport/mv_pport.ko /lib/modules/$Kernel/extra/ || exit 1
        mkdir -p /opt/sophos/lib/drivers/pport
        echo "Installing pport/Module.symvers ..."
        install pport/Module.symvers /opt/sophos/lib/drivers/pport || exit 1

        #############################################
        # Build/Install netagent host driver
        #############################################
        echo ""
        echo "Building netagent host module ..."
        PPORT_INC_DIR=${DRV_DIR}/pport FACILITY_INC_DIR=${DRV_DIR}/pcie_ep_octeontx/host/drivers/legacy/modules/driver/src/host/linux/kernel/drv \
        make -C netagent/module-host || exit 1
        echo "Installing mv_nwa_host module ..."
        install netagent/module-host/mv_nwa_host.ko /lib/modules/$Kernel/extra/ || exit 1

        #############################################
        # Build/Install custom_mod driver
        #############################################
        # Note: Fastpath team does not compile/use this driver. It is a sample app
        echo ""
        echo "Building mv_cust module ..."
        PPORT_INC_DIR=${DRV_DIR}/pport FACILITY_INC_DIR=${DRV_DIR}/pcie_ep_octeontx/host/drivers/legacy/modules/driver/src/host/linux/kernel/drv \
        make -C custom_mod || exit 1
        echo "Installing mv_cust module ..."
        install custom_mod/mv_cust.ko /lib/modules/$Kernel/extra/ || exit 1

        #############################################
        # Build/Install rpc_provider driver
        #############################################
        # Note: Fastpath team does not compile/use this driver. It is a sample app
        echo ""
        echo "Building rpc_provider module ..."
        FACILITY_INC_DIR=${DRV_DIR}/pcie_ep_octeontx/host/drivers/legacy/modules/driver/src/host/linux/kernel/drv \
        make -C rpc_provider || exit 1
        echo "Installing rpc_provider module ..."
        install rpc_provider/rpc_provider.ko /lib/modules/$Kernel/extra/ || exit 1

        #############################################
        # Build/Install pcie_ep_octeontx host driver
        #############################################
        echo ""
        echo "Building octeon_drv, octnic, mgmt_net modules ..."
        PORT_EXTENDER_ENABLED=1 \
        PPORT_INC_DIR=${DRV_DIR}/pport \
        PCIE_HOST=${DRV_DIR}/pcie_ep_octeontx/host/drivers/legacy/modules/driver/src/host/linux/kernel/drv \
        make -C pcie_ep_octeontx/host || exit 1
        echo "Installing octeon_drv and octnic modules ..."
        install pcie_ep_octeontx/host/drivers/legacy/modules/driver/bin/octeon_drv.ko /lib/modules/$Kernel/extra/ || exit 1
        install pcie_ep_octeontx/host/drivers/legacy/modules/driver/bin/octnic.ko /lib/modules/$Kernel/extra/ || exit 1
        echo "Installing mgmt_net module ..."
        install pcie_ep_octeontx/host/drivers/mgmt_net/mgmt_net.ko /lib/modules/$Kernel/extra/ || exit 1

        #############################################
        # Build/Install pcie_host_armada driver
        #############################################
        echo ""
        echo "Building mv_armada_drv, mv_giu_drv, and mv_pcinet_drv modules ..."
        export KBUILD_EXTRA_SYMBOLS="${DRV_DIR}/pport/Module.symvers ${DRV_DIR}/pcie_host_armada/Module.symvers"
        PPORT_INC_DIR=${DRV_DIR}/pport MV_PCIE_EP_HOST=m \
        make -C pcie_ep_armada || exit 1
        echo "Installing mv_armada_drv module ..."
        install pcie_ep_armada/mv_armada_drv.ko /lib/modules/$Kernel/extra/ || exit 1
        echo "Installing mv_giu_drv module ..."
        install pcie_ep_armada/mv_giu_drv.ko /lib/modules/$Kernel/extra/ || exit 1
        echo "Installing mv_pcinet_drv module ..."
        install pcie_ep_armada/mv_pcinet_drv.ko /lib/modules/$Kernel/extra/ || exit 1

        echo ""
        echo "depmod -a"
        depmod -a

        # Make scripts in /opt/marvell/bin executable
        chmod -R 755 /opt/marvell/bin

        echo ""
        echo "Setting /opt/marvell/bin in PATH"
        PATH_SCRIPT=/etc/profile.d/marvell_bin_path.sh
        echo "export PATH=/opt/marvell/bin:\${PATH}" > $PATH_SCRIPT
        . $PATH_SCRIPT

## x86 xgs-bsp utilities
The xgs-bsp utilities are a suite of tools used to manage the NPU from the x86.
### Build instructions
    PATH=$PATH:/opt/marvell/toolchain/bin
    cd xgs-bsp
    ./mk
### Installation instructions
    mkdir -p /opt/sophos/lib
    mkdir -p /opt/sophos/bin
    mkdir -p /opt/sophos/include
    mkdir -p /opt/sophos/keys
    mkdir -p /opt/sophos/efi
    mdkir -p /opt/sophos/conf/

    cp x86_64/lib/*         /opt/sophos/lib/
    cp x86_64/bin/*         /opt/sophos/bin/
    cp x86_64/scripts/*     /opt/sophos/bin/
    cp x86_64/include/*     /opt/sophos/include
    cp x86_64/keys/*        /opt/sophos/keys
    cp x86_64/efi/*         /opt/sophos/efi
    cp x86_64/conf/01-xgs-host-logging.conf /opt/sophos/conf/

    PATH_SCRIPT=/etc/profile.d/xgs_bsp_path.sh
    LIB_SCRIPT=/etc/ld.so.conf.d/xgs-bsp.conf
    echo "export PATH=/opt/sophos/bin:\${PATH}" > $PATH_SCRIPT
    echo "# XGS-BSP support" > $LIB_SCRIPT
    echo "/opt/sophos/lib" >> $LIB_SCRIPT
    #update config
    . $PATH_SCRIPT
    ldconfig
    # Make ssh keys accessable by owner only.
    chmod 600 /opt/sophos/keys/*
    # copy system config files to their proper directories
    cp "/opt/sophos/conf/01-xgs-host-logging.conf" "/etc/rsyslog.d/"
    systemctl restart rsyslog
