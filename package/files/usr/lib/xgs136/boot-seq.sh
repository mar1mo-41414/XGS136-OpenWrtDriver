#!/bin/sh
# XGS136 NPU boot sequence (Stage 3b, v6).
#
# Runs unattended from /etc/init.d/xgs136-npu at boot:
#   1. start the target-console logger (/dev/ttyS2 -> /tmp/ttyS2.log)
#   2. wait for the NPU PCIe endpoint and its facility table
#      (the coprocessor boots independently and may lag the host)
#   3. load all five host modules in SFOS order (this completes the
#      facility handshake the target waits for before starting
#      NetAgent / usfp; the GIU probe sets 'Host Management Ready')
#   4. open the GIU trunk promptly: usfp parks at the 'Host
#      Management Ready' poll and enters its ~30 s NMP wait the
#      moment the GIU probe completes, so the open must land in
#      that window. Retry on echo timeout (target stack still
#      coming up), stop at once on EFAULT (mgmt path wedged /
#      responder gone, further tries cannot succeed).
#   5. wait for NetAgent to create the pport netdevs
#   6. load rpcprog (RPC channel open + LIF/tag programming; the
#      module re-verifies at +30 s and +90 s against the usfp LIF
#      wipe that lands ~13 s after the facility handshake)
#   7. wait for netifd to bring lan (br-lan) up and run a final
#      connectivity check through the bridge
#
# Everything is logged to /tmp/xgs136-boot.log (tmpfs, per boot).
# v1 failed the trunk open: it fired ~30 s after the GIU load while
# the target was still booting, the mgmt echo (cmd 9) timed out, and
# usfp's NMP window closed unused.
# v2 gated the open on the target console marker "Waiting for NMP
# initialization", but the logger launch used nohup, which this
# BusyBox does not have; no target log was captured and the fallback
# fixed 120 s wait overshot the window. First open timed out on the
# mgmt echo, later tries returned EFAULT.
# v3 fixed the logger and added a fw_ready (BAR0+0x4000) gate
# signal. Measured: neither signal fires
# before the window - the NMP marker exists only in the target's
# /var/log/messages (usfp logs do not reach the console), and
# fw_ready is not published before NMP completes. The target log
# (read afterwards via the console) showed usfp entering the NMP
# wait in the same second the host finished loading mv_giu_drv and
# timing out 30 s later. The window is anchored to the GIU load,
# not to any later signal; v4 therefore opens immediately after
# the module loads.
# v5 is v4 plus a firewall check for the label-1 port: fw4 accepts
# input on pport_l0s0p1 only because the bench firewall config
# lists the device in the lan zone's device list (a UCI network
# definition does not work - netifd reports the pport device as
# unavailable). The address itself stays a manual assignment in
# step 7 of this script.
# v6 (Stage 3b) drops the manual address assignment and the fw4
# device-list workaround: netifd accepts pport devices once its
# config is (re)loaded after the pports exist (measured in Stage
# 3b - bridge membership and a direct static interface both come
# up), so addressing and zone membership are left to UCI/netifd.
# Step 7 now waits for netifd to bring the lan interface up and
# verifies connectivity through br-lan.

LOG=/tmp/xgs136-boot.log
MODDIR=/lib/modules/6.12.112
LIB=/usr/lib/xgs136
PCIDEV=/sys/bus/pci/devices/0000:01:00.0
TLOG=/tmp/ttyS2.log
LAN_PEER=192.168.1.2

exec >>"$LOG" 2>&1
log() { echo "[$(date '+%H:%M:%S')] $*"; }
log "=== xgs136 boot sequence start (v6) ==="

# --- 1. target console logger -------------------------------------
start_logger() {
	python3 "$LIB/serlog.py" /dev/ttyS2 115200 "$TLOG" \
		</dev/null >/tmp/serlog.out 2>/tmp/serlog.err &
}
if mkdir /tmp/ttyS2-logger.lock 2>/dev/null; then
	start_logger
	sleep 2
	if [ -s "$TLOG" ]; then
		log "ttyS2 logger started"
	else
		log "ttyS2 logger failed, retrying: $(cat /tmp/serlog.err 2>/dev/null)"
		start_logger
		sleep 2
		[ -s "$TLOG" ] && log "ttyS2 logger started (retry)" \
			|| log "ttyS2 logger FAILED: $(cat /tmp/serlog.err 2>/dev/null)"
	fi
fi

# --- 2. wait for the endpoint and the facility table --------------
n=0
while [ ! -e "$PCIDEV" ] && [ $n -lt 36 ]; do
	[ $((n % 6)) -eq 0 ] && echo 1 > /sys/bus/pci/rescan 2>/dev/null
	sleep 5; n=$((n+1))
done
if [ -e "$PCIDEV" ]; then
	log "PCI endpoint 11ab:7080 present (after ~$((n*5))s)"
else
	log "PCI endpoint 11ab:7080 NOT found after ~180s, continuing anyway"
fi

if [ -e "$PCIDEV" ] && [ -x "$LIB/barprobe" ]; then
	echo 1 > "$PCIDEV/enable" 2>/dev/null
	n=0; found=0
	while [ $n -lt 12 ]; do
		if "$LIB/barprobe" "$PCIDEV/resource2" 16777216 2>/dev/null \
		   | grep -q "FACILITY cookie total hits: 1"; then
			found=1; break
		fi
		sleep 5; n=$((n+1))
	done
	echo 0 > "$PCIDEV/enable" 2>/dev/null
	log "facility table: found=$found (after ~$((n*5))s of polling)"
fi

# --- 3. module loads in SFOS order ---------------------------------
ins() { # ins <file.ko> [module params...]
	f=$1; shift
	if grep -q "^${f%.ko} " /proc/modules; then
		log "insmod $f: already loaded"
		return 0
	fi
	insmod "$MODDIR/$f" "$@"
	log "insmod $f $* -> rc=$?"
}

ins mv_pport.ko
ins mv_armada_drv.ko
ins mv_giu_drv.ko num_qs_per_tc=4
ins mv_pcinet_drv.ko
ins mv_nwa_host.ko

# --- 4. trunk open inside the NMP window ---------------------------
n=0
while ! ip link show dev mv-pcimux0 >/dev/null 2>&1 && [ $n -lt 30 ]; do
	sleep 1; n=$((n+1))
done
if ip link show dev mv-pcimux0 >/dev/null 2>&1; then
	log "mv-pcimux0 device present after ${n}s"
else
	log "mv-pcimux0 device NOT present after ${n}s"
fi

# The NMP wait starts when the GIU probe completes (see header).
# First try after a short settle, then retry while the failure is a
# timeout; give up the window after ~120 s of tries.
sleep 3
try=1; opened=0; elapsed=3
while [ $try -le 10 ]; do
	ip link set mv-pcimux0 up 2>/tmp/trunk.err
	rc=$?
	err=$(cat /tmp/trunk.err)
	if [ $rc -eq 0 ]; then
		log "trunk mv-pcimux0 up on try $try (~${elapsed}s after loads)"
		opened=1; break
	fi
	log "trunk open try $try failed rc=$rc: $err"
	case "$err" in
		*"Operation timed out"*) ;;
		*) log "trunk open: non-timeout failure, not retrying"; break ;;
	esac
	try=$((try+1))
	[ $elapsed -ge 120 ] && break
	sleep 10; elapsed=$((elapsed+15))
done
[ $opened -eq 1 ] || log "trunk open FAILED (opened=$opened, tries=$((try-1)))"

n=0
while [ "$(cat /sys/kernel/nwa_pports/status 2>/dev/null)" != "1" ] \
      && [ $n -lt 120 ]; do
	sleep 1; n=$((n+1))
done
log "nwa_pports/status=$(cat /sys/kernel/nwa_pports/status 2>/dev/null) after ${n}s"

# --- 5. management link and ports up -------------------------------
ip link set mvmgmt0 up 2>/dev/null
log "mvmgmt0 up -> rc=$?"
if uci show firewall 2>/dev/null | grep -q mvmgmt0; then
	log "fw4: mvmgmt0 present in firewall config"
else
	log "fw4: WARNING - no mvmgmt0 entry in firewall config"
fi
if ubus call network.device status '{"name":"pport_l0s0p1"}' 2>/dev/null | grep -q '"present": true'; then
	log "netifd: pport_l0s0p1 already present in netifd"
else
	log "netifd: pport_l0s0p1 not yet present in netifd (step 7 waits)"
fi

cnt=0
for d in /sys/class/net/pport_*; do
	[ -e "$d" ] || continue
	ip link set "$(basename "$d")" up
	cnt=$((cnt+1))
done
log "pports brought up: $cnt"

# --- 6. RPC channel + LIF/tag programming --------------------------
ins rpcprog.ko

# --- 7. netifd integration wait and final check --------------------
# Addressing is UCI/netifd territory now (lan on br-lan carries
# address from /etc/config/network). netifd loads its config
# before the pports exist; whether it picks the devices up from
# the NEWLINK events alone is what this wait measures. Poll the
# lan interface state for up to ~120 s.
n=0; lanup=0
while [ $n -lt 24 ]; do
	st=$(ubus call network.interface dump 2>/dev/null | jsonfilter -e '@.interface[@.interface="lan"].up' 2>/dev/null)
	if [ "$st" = "true" ]; then lanup=1; break; fi
	sleep 5; n=$((n+1))
done
log "netifd lan up=$lanup (after ~$((n*5))s of polling)"
ubus call network.interface dump 2>/dev/null | jsonfilter \
	-e '@.interface[@.interface="lan"].available' \
	-e '@.interface[@.interface="wan"].available' 2>/dev/null | tr '\n' ' ' \
	| sed 's/^/netifd available (lan, wan): /' >>"$LOG"

# rpcprog re-verifies at +30 s and +90 s; wait for both rounds so the
# final check measures the settled state, LIF wipe included.
sleep 100
log "--- final check ---"
log "nwa_pports/status=$(cat /sys/kernel/nwa_pports/status 2>/dev/null)"
log "br-lan addr: $(ip -4 addr show br-lan 2>/dev/null | grep inet)"
ping -I br-lan -c 3 -W 2 "$LAN_PEER"
log "ping via br-lan -> rc=$?"
ip -s link show pport_l0s0p1 | head -8
dmesg | grep rpcprog | tail -25
log "=== xgs136 boot sequence done ==="
