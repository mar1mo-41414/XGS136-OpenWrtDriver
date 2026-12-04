#!/bin/bash

if [ ! -e /tmp/sophos_x86_addr.txt ]; then
    echo "Host IPv6 address is unknown"
    exit 1
fi

export NTP_CONF=/tmp/ntp.conf

killall ntpd
echo "server `cat /tmp/sophos_x86_addr.txt` iburst" > ${NTP_CONF}
echo "restrict default nomodify nopeer noquery limited kod" >> ${NTP_CONF}
echo "restrict 127.0.0.1" >> ${NTP_CONF}
echo "restrict [::1]" >> ${NTP_CONF}
/usr/sbin/ntpd -g -c ${NTP_CONF}
