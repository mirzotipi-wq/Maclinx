#!/usr/bin/env bash
# tests/coreaudio/test_hal_rate_follow.sh <bin-dir> <arch>
# Plays a 1000 Hz tone of 2 s from an AudioQueue made at 22050, 44100 and 48000 Hz to each of the fixture's sinks
# (which run at 48000, 44100 and 32000 Hz), records what each sink is sent, and checks that the tone is still 1000 Hz
# and has a coarse captured duration. A null-sink monitor can miss up to 1 s at startup;
# this tolerance is not a continuity or dropout guarantee, and no physical latency is measured.
# The rates of the queue and the device may differ, the pitch may not.
# The host's default sink is put back afterwards. Needs test_hal_rate_follow_<arch> in <bin-dir>.
set -uo pipefail
BIN=$(cd "${1:?usage: test_hal_rate_follow.sh <bin-dir> <arch>}" && pwd) || exit 1
ARCH=${2:?usage: test_hal_rate_follow.sh <bin-dir> <arch>}
HERE=$(cd "$(dirname "$0")" && pwd) || exit 1
OLD_SINK=$(pactl get-default-sink) || exit 1
[ -n "$OLD_SINK" ] || exit 1
TMP=$(mktemp -d) || exit 1
FIXTURE_OWNER=$TMP
fixture_attempted=0
default_changed=0
PAREC=
cleanup() {
	local status=$? failed=0
	trap - EXIT
	if [ -n "$PAREC" ]; then kill "$PAREC" 2>/dev/null || true; wait "$PAREC" 2>/dev/null || true; fi
	if [ "$default_changed" -eq 1 ]; then pactl set-default-sink "$OLD_SINK" || failed=1; fi
	if [ "$fixture_attempted" -eq 1 ]; then "$HERE/fixture-hal.sh" down "$FIXTURE_OWNER" || failed=1; fi
	rm -rf "$TMP" || failed=1
	if [ "$failed" -ne 0 ]; then echo "FAIL: rate-follow cleanup failed" >&2; status=1; fi
	exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
fixture_attempted=1
"$HERE/fixture-hal.sh" up "$FIXTURE_OWNER" >/dev/null || exit 1

rc=0
for sink in darling-hal-48k:48000 darling-hal-44k:44100 darling-hal-51:32000; do
	name=${sink%:*}; sinkrate=${sink#*:}
	default_changed=1
	pactl set-default-sink "$name" || exit 1
	for qrate in 22050 44100 48000; do
		parec -d "$name.monitor" --format=s16le --rate="$sinkrate" --channels=1 --raw > "$TMP/cap.raw" 2> "$TMP/capture.log" &
		PAREC=$!
		sleep 1
		timeout -s KILL 60 darling shell "/Volumes/SystemRoot$BIN/test_hal_rate_follow_$ARCH" "$qrate" 2 </dev/null > "$TMP/out.txt" 2>&1
		guest_status=$?
		sleep 1
		capture_alive=0
		if kill -0 "$PAREC" 2>/dev/null; then capture_alive=1; fi
		kill "$PAREC" 2>/dev/null || true
		wait "$PAREC" 2>/dev/null; capture_status=$?; PAREC=
		if [ "$guest_status" -ne 0 ] || ! grep -qx 'PLAYED' "$TMP/out.txt" \
			|| ! grep -qx 'test_hal_rate_follow: OK' "$TMP/out.txt" \
			|| grep -Eq '^FAIL([ :]|$)' "$TMP/out.txt"; then
			echo "$name queue ${qrate} Hz: FAIL (guest exit $guest_status or missing drain result)"
			cat "$TMP/out.txt"; rc=1; continue
		fi
		if [ "$capture_alive" -ne 1 ] || { [ "$capture_status" -ne 0 ] && [ "$capture_status" -ne 143 ]; }; then
			echo "$name queue ${qrate} Hz: FAIL (capture exited $capture_status)"
			cat "$TMP/capture.log"; rc=1; continue
		fi
		if result=$(python3 -I - "$TMP/cap.raw" "$sinkrate" <<'PY'
import struct, sys
raw = open(sys.argv[1], 'rb').read()
rate = int(sys.argv[2])
if len(raw) % 2:
    print('FAIL: partial PCM sample in monitor capture'); sys.exit(1)
s = struct.unpack('<%dh' % (len(raw) // 2), raw)
loud = [i for i, v in enumerate(s) if abs(v) > 3000]
if len(loud) < rate // 4:
    print('FAIL: insufficient signal in monitor capture'); sys.exit(1)
a, b = loud[0], loud[-1]
# frequency: rising zero crossings of the loud part
seg = s[a:b]
n = sum(1 for i in range(1, len(seg)) if seg[i - 1] < 0 <= seg[i])
dur = (b - a) / rate
frequency = n / dur
valid = abs(frequency - 1000) < 20 and 1.0 < dur < 2.6
print('%s: monitor tone %.1f Hz for %.2f s at requested capture rate %d Hz' %
      ('PASS' if valid else 'FAIL', frequency, dur, rate))
sys.exit(0 if valid else 1)
PY
); then capture_ok=1; else capture_ok=0; fi
		devrate=$(grep DEVICE_RATE "$TMP/out.txt" | head -1)
		echo "$name ($devrate) queue ${qrate} Hz: $result"
		[ "$capture_ok" -eq 1 ] || rc=1
	done
done
exit $rc
