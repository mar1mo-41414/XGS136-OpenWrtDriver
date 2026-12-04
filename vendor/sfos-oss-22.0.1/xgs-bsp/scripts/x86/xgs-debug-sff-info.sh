#!/bin/busybox ash

# gather all of the sff information

echo $0 $(/bin/date -u +\[%FT%T.%9NZ\])
export IP_ADDR=$(xgs-arm-ip6-addr.sh)
ping6 -c 1 -W 3 ${IP_ADDR} >/dev/null 2>&1
if [ "x$?" != "x0" ]; then
    echo "NPU management interface not up. Cannot gather SFF information."
    exit 1
fi

PHY_COUNT=$(xgs-platform | grep phy | grep label | wc -l)
p=0
while [ $p -lt ${PHY_COUNT} ]; do
    xgs-sff-decode $p
    p=$((p+1))
done
