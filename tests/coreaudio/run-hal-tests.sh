#!/usr/bin/env bash
# tests/coreaudio/run-hal-tests.sh <bin-dir> <arch> [test...]
# Runs the HAL property tests of this directory inside Darling, against the PulseAudio null devices of
# fixture-hal.sh, which are unloaded afterwards. <bin-dir> holds the programs as <test>_<arch>, built with
#   guest-cc.sh -a <arch> -o <bin-dir>/<test>_<arch> tests/coreaudio/<test>.c -framework CoreAudio -framework CoreFoundation
# The host's default sink/source are restored with checked cleanup. Results distinguish PASS, SKIP and FAIL.
# Exit 0: completed with at least one pass and no failures; 77: all skipped; 1: failure; 64: unsupported test.
set -uo pipefail
BIN=${1:?usage: run-hal-tests.sh <bin-dir> <arch> [test...]}
ARCH=${2:?usage: run-hal-tests.sh <bin-dir> <arch> [test...]}
shift 2
TESTS=("$@")
[ ${#TESTS[@]} -gt 0 ] || TESTS=(test_device_uid test_hal_rate test_hal_transport test_hal_volume test_hal_properties)
HERE=$(cd "$(dirname "$0")" && pwd) || exit 1
BIN=$(cd "$BIN" && pwd) || exit 1

completion_pattern() {
	case "$1" in
		test_device_list_notifications) printf '^PASS$\n' ;;
		test_device_uid|test_hal_rate|test_hal_transport|test_hal_volume|test_hal_properties|test_object_ids|test_output_latency|test_stream_formats|test_io_race|test_auhal)
			printf '^%s: OK([ (]|$)\n' "$1" ;;
		*) echo "Unsupported test $1: register its actual completion marker or use its dedicated runner" >&2; return 1 ;;
	esac
}
for t in "${TESTS[@]}"; do
	completion_pattern "$t" >/dev/null || exit 64
done

TMP=$(mktemp -d) || exit 1
FIXTURE_OWNER=$TMP
fixture_attempted=0
defaults_changed=0
OLD_SINK=
OLD_SOURCE=
cleanup() {
	local status=$? failed=0
	trap - EXIT
	if [ "$defaults_changed" -eq 1 ]; then
		pactl set-default-sink "$OLD_SINK" || failed=1
		pactl set-default-source "$OLD_SOURCE" || failed=1
	fi
	if [ "$fixture_attempted" -eq 1 ]; then
		"$HERE/fixture-hal.sh" down "$FIXTURE_OWNER" || failed=1
	fi
	rm -rf "$TMP" || failed=1
	if [ "$failed" -ne 0 ]; then
		echo "FAIL: HAL fixture/default-device cleanup failed" >&2
		status=1
	fi
	exit "$status"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

OLD_SINK=$(pactl get-default-sink) || exit 1
OLD_SOURCE=$(pactl get-default-source) || exit 1
[ -n "$OLD_SINK" ] && [ -n "$OLD_SOURCE" ] || { echo "FAIL: defaults unavailable" >&2; exit 1; }
fixture_attempted=1
"$HERE/fixture-hal.sh" up "$FIXTURE_OWNER" >/dev/null || exit 1
# the tests that look at the default devices find the fixture's, not the real ones
defaults_changed=1
pactl set-default-sink darling-hal-48k || exit 1
pactl set-default-source darling-hal-mic || exit 1

rc=0; passed=0; skipped=0; failed=0
for t in "${TESTS[@]}"; do
	out="$TMP/$t.log"
	timeout -s KILL 120 darling shell "/Volumes/SystemRoot$BIN/${t}_$ARCH" </dev/null > "$out" 2>&1
	status=$?
	[ -n "${VERBOSE:-}" ] && cat "$out"
	marker=$(completion_pattern "$t")
	if { [ "$status" -ne 0 ] && [ "$status" -ne 77 ]; } || grep -Eq '(^FAIL([ :]|$)|: FAILED([ (]|$)|^FAILED:)' "$out"; then
		echo "$t ($ARCH): FAIL (exit $status)"
		cat "$out"
		failed=$((failed + 1)); rc=1
	elif [ "$status" -eq 77 ] || grep -Eq '^SKIP([ :]|$)' "$out"; then
		echo "$t ($ARCH): SKIP"
		grep -E '^SKIP([ :]|$)' "$out" || true
		skipped=$((skipped + 1))
	elif ! grep -Eq "$marker" "$out"; then
		echo "$t ($ARCH): FAIL (exit 0 without required completion marker)"
		cat "$out"
		failed=$((failed + 1))
		rc=1
	else
		echo "$t ($ARCH): PASS (completion marker observed; $(grep -c '^PASS' "$out" || true) per-check records)"
		grep -E "$marker" "$out"
		passed=$((passed + 1))
	fi
done
echo "HAL results: $passed passed, $skipped skipped, $failed failed"
if [ "$rc" -eq 0 ] && [ "$passed" -eq 0 ]; then rc=77; fi
exit $rc
