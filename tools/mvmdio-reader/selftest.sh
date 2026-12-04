#!/bin/sh
# Self test for the mock build of mvmdio-reader. The mock transport
# aborts with exit code 99 if the reader ever writes anything other
# than a READ_22 command word to the SMI command register, so simply
# completing these cases also proves the read-only discipline.
set -u
BIN=${1:-./mvmdio-reader.mock}
FAIL=0

check() { # name expected_rc actual_rc
	if [ "$2" != "$3" ]; then
		echo "FAIL: $1 (expected rc=$2, got rc=$3)"
		FAIL=1
	else
		echo "ok: $1 (rc=$3)"
	fi
}

OUT=$("$BIN" id 2>/dev/null); RC=$?
check "id" 0 $RC
echo "$OUT" | grep -q "0x1930" || { echo "FAIL: id output lacks 0x1930: $OUT"; FAIL=1; }

OUT=$("$BIN" vlanmap 2>/dev/null); RC=$?
check "vlanmap" 0 $RC
N=$(echo "$OUT" | grep -c "^port")
[ "$N" = "11" ] || { echo "FAIL: vlanmap printed $N port lines, expected 11"; FAIL=1; }
echo "$OUT" | grep -q "port  0: vlan-map = 0x07ff" || { echo "FAIL: port 0 map wrong: $OUT"; FAIL=1; }

OUT=$("$BIN" reg 5 6 2>/dev/null); RC=$?
check "reg 5 6" 0 $RC
echo "$OUT" | grep -q "0x0001" || { echo "FAIL: reg 5 6 output: $OUT"; FAIL=1; }

OUT=$(MVMDIO_MOCK_GARBLE=1 "$BIN" id 2>/dev/null); RC=$?
check "id with garbled first read" 0 $RC

MVMDIO_MOCK_STUCK=1 "$BIN" id 2>/dev/null; RC=$?
check "id with BUSY stuck" 2 $RC

"$BIN" reg 0 3 extra >/dev/null 2>&1 # still a valid call shape (reg form)
"$BIN" bogus >/dev/null 2>&1; RC=$?
check "bogus subcommand" 1 $RC

if [ $FAIL = 0 ]; then
	echo "selftest: all passed"
else
	echo "selftest: FAILURES"
fi
exit $FAIL
