#!/bin/sh
# XGS136 coprocessor driver package installer.
#
# Installs the prebuilt NPU host drivers (kernel 6.12.112 only) and the
# unattended boot sequence onto a running OpenWrt 25.12.6 system.
#
# What it does:
#   - verifies the running kernel is exactly 6.12.112 (aborts otherwise)
#   - copies files/ over / preserving permissions and the rc.d symlink
#   - verifies the installed .ko files against modules/ by md5
#   - drops network.uci as /etc/config/network.xgs136-sample
#     (the live network config is NEVER overwritten; apply it manually)
#
# Environment:
#   ROOT   - install under this prefix instead of / (for inspection)
#
# After installation, review the network sample, apply it manually,
# and reboot. Boot progress is logged to /tmp/xgs136-boot.log.

set -u

PKGDIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT=${ROOT:-}
KVER_REQUIRED=6.12.112
MODDIR=lib/modules/$KVER_REQUIRED

fail() { echo "install.sh: ERROR: $*" >&2; exit 1; }
info() { echo "install.sh: $*"; }

[ -d "$PKGDIR/files" ] || fail "files/ not found next to install.sh"
[ -d "$PKGDIR/modules/$KVER_REQUIRED" ] || fail "modules/$KVER_REQUIRED not found"

# --- safety checks ---------------------------------------------------
if [ -z "$ROOT" ] && [ "$(id -u)" != "0" ]; then
	fail "must run as root"
fi

RUNNING_KVER=$(uname -r)
if [ "$RUNNING_KVER" != "$KVER_REQUIRED" ]; then
	fail "kernel $RUNNING_KVER != required $KVER_REQUIRED (modules are vermagic-locked)"
fi
info "kernel check ok: $RUNNING_KVER"

if [ -f /etc/openwrt_release ]; then
	REL=$(grep '^DISTRIB_RELEASE=' /etc/openwrt_release | cut -d= -f2 | tr -d "'\"")
	if [ "$REL" != "25.12.6" ]; then
		info "WARNING: OpenWrt release is '$REL', package targets 25.12.6"
	fi
fi

# The endpoint must be the XGS136 coprocessor. Warn only: the drivers
# simply will not bind on other hardware.
if [ -z "$ROOT" ] && ! lspci 2>/dev/null | grep -q '11ab:7080'; then
	info "WARNING: PCIe device 11ab:7080 not seen via lspci (continuing)"
fi

# --- install files ---------------------------------------------------
info "installing files/ -> ${ROOT:-/}"
cp -a "$PKGDIR/files/." "$ROOT/" || fail "copy failed"

# rc.d enable link (cp -a carries it, but recreate if it was flattened)
LINK="$ROOT/etc/rc.d/S99xgs136-npu"
if [ ! -L "$LINK" ]; then
	rm -f "$LINK"
	ln -s ../init.d/xgs136-npu "$LINK" || fail "cannot create rc.d link"
fi
[ -x "$ROOT/etc/init.d/xgs136-npu" ] || fail "init.d script not executable after copy"
[ -x "$ROOT/usr/lib/xgs136/boot-seq.sh" ] || fail "boot-seq.sh not executable after copy"

# --- verify modules --------------------------------------------------
info "verifying module checksums"
bad=0
for ko in "$PKGDIR/modules/$KVER_REQUIRED"/*.ko; do
	name=$(basename "$ko")
	want=$(md5sum "$ko" | cut -d' ' -f1)
	got=$(md5sum "$ROOT/$MODDIR/$name" 2>/dev/null | cut -d' ' -f1)
	if [ "$want" != "$got" ]; then
		echo "install.sh: ERROR: md5 mismatch: $name" >&2
		bad=1
	fi
done
[ "$bad" = "0" ] || fail "module verification failed"
info "all 6 modules verified"

# --- network config: sample only, never overwrite --------------------
if [ -f "$PKGDIR/network.uci" ]; then
	cp "$PKGDIR/network.uci" "$ROOT/etc/config/network.xgs136-sample" \
		|| fail "cannot place network sample"
	info "network sample placed at /etc/config/network.xgs136-sample"
	info "review it, fill in the PPPoE credentials, and apply it to"
	info "/etc/config/network MANUALLY - the live config was not touched"
fi

info "done. Reboot to run the boot sequence; check /tmp/xgs136-boot.log afterwards."
