#!/bin/sh
# Self test for mvmdio-stats against the simulated switch (-DMVMDIO_MOCK).
# The mock aborts with exit 99 on any write outside the permitted
# pattern, so a passing run also proves the write discipline.
set -u
BIN=${1:-./mvmdio-stats.mock}
fail=0

check() {
	desc=$1; expect_rc=$2; shift 2
	out=$("$@" 2>/tmp/mvmdio-stats-test.err)
	rc=$?
	if [ "$rc" -ne "$expect_rc" ]; then
		echo "FAIL: $desc (rc=$rc, want $expect_rc)"
		sed 's/^/  stderr: /' /tmp/mvmdio-stats-test.err
		fail=1
		return
	fi
	echo "ok: $desc"
}

expect_line() {
	desc=$1; line=$2; shift 2
	out=$("$@" 2>/dev/null)
	rc=$?
	if [ "$rc" -ne 0 ]; then
		echo "FAIL: $desc (rc=$rc)"
		fail=1
		return
	fi
	if ! printf '%s\n' "$out" | grep -qxF "$line"; then
		echo "FAIL: $desc (missing line: $line)"
		printf '%s\n' "$out" | head -5
		fail=1
		return
	fi
	echo "ok: $desc"
}

# Mock counter table: value = 0x10000000 + (port<<16) + (bank<<12) + idx
exp() { printf 'port %2d %-16s = %u' "$1" "$2" "$3"; }
# port 5, InBroadcasts (bank0 idx 6): 0x10050006 = 268763142
expect_line "counter port5 InBroadcasts" \
	"$(exp 5 InBroadcasts 268763142)" $BIN counter 5 6
# port 0, OutDiscards (bank1 idx 30 = 0x41e): 0x1000101e = 268439582
expect_line "counter port0 OutDiscards" \
	"$(exp 0 OutDiscards 268439582)" $BIN counter 0 0x41e
# port 10, InFiltered (bank1 idx 1): 0x100a1001 = 269094913
expect_line "counter port10 InFiltered" \
	"$(exp 10 InFiltered 269094913)" $BIN counter 10 0x401

n=$($BIN mib 3 2>/dev/null | grep -c '^port')
if [ "$n" -eq 13 ]; then echo "ok: mib prints 13 counters"; else
	echo "FAIL: mib line count $n != 13"; fail=1; fi

n=$($BIN mib-all 2>/dev/null | grep -c '^port')
if [ "$n" -eq 143 ]; then echo "ok: mib-all prints 143 counters"; else
	echo "FAIL: mib-all line count $n != 143"; fail=1; fi

check "bad port rejected" 1 $BIN counter 11 6
check "bad counter rejected" 1 $BIN counter 0 0x420
check "bad counter rejected (gap)" 1 $BIN counter 0 32

# A garbled first read must be recovered by the verified-read / median
# logic and still return the exact mock value.
expect_line "garble recovery" \
	"$(exp 5 InBroadcasts 268763142)" \
	env MVMDIO_MOCK_GARBLE=1 $BIN counter 5 6

# BUSY stuck: the transaction layer must time out, not hang or write.
check "stuck busy times out" 2 env MVMDIO_MOCK_STUCK=1 $BIN counter 5 6

if [ "$fail" -ne 0 ]; then
	echo "SELFTEST FAILED"
	exit 1
fi
echo "SELFTEST PASSED"
