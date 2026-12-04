# XGS BSP Libraries and Tools

Repository for various BSP libraries and tools for use on the XGS
platforms.  Please see the most current version of bsp-arch.pdf for
background.  This document is published on OneDrive for Sophos
internal users on Assembla for external users (or ask for it via
email).

## Tools

    cli tools that exercise the API are in ./tools

## List of APIs

    ./include/ contains the APIs

    xgs_eeprom.h
    xgs_ftw.h
    xgs_i2c.h
    xgs_mdio.h
    xgs_platform.h
    xgs_poe.h
    xgs_spi_cpld.h

## XGS Platform API

This section describes the following files and directories relating to
the platform API.

include

    xgs_platform.h contains the definition of the API

data

    READMEs that describe what the platform database looks like and a
    mockup file that feeds into the tools that exercise the API.

    Please make sure to read the **data/README**.

## Sample: Running the xgs-platform tool

* Make sure that `aarch64-marvell-linux-gnu-gcc` is in your PATH

* Build

    ./mk

* Set LD_LIBRARY_PATH

    export LD_LIBRARY_PATH="$(/bin/pwd)/install/x86_64/lib"

* Create the database

    install/x86_64/bin/xgs-platform-init -m data/xgs7500_mockup.txt

* Dump the database to stdout (reads from /tmp)

    install/x86_64/bin/xgs-platform

* Read a single key

    $ install/x86_64/bin/xgs-platform npu0.phy21.eth
    npu0.phy21.eth=20
