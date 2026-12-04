#!/bin/bash
# Remote syslogging for XGS platforms

ADDRFILE="/tmp/sophos_x86_addr.txt"

# Configure remote syslogging
if [[ -f $ADDRFILE ]]; then
    # get host address
    echo "`cat /tmp/sophos_x86_addr.txt`%514" > /tmp/remote_syslog.txt
    # Turn on the forwarding
    pkill -sigusr1 xgs_log_fwd
    touch /tmp/rmessages
    exit 0
else
    exit 1
fi
