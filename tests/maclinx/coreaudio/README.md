# CoreAudio validation lanes

Keep host implementation tests, harness tests, guest API observations and physical
audio measurements separate. The Wave 06 script regressions execute the actual
inherited shell scripts with isolated command doubles. They do not launch Darling,
contact PulseAudio/PipeWire or validate audio delivery. A source-SDK Mach-O compile
also does not establish successful guest execution.

## Inherited test corrections

`tests/coreaudio/test_output_latency.c` compares an IOProc's sample-time lead with
the device's latency and safety-offset properties. It now publishes callback
observations through C11 atomics, requires those atomics to be lock-free, counts
valid and invalid observations separately, rejects nonfinite/negative leads,
checks property sizes and a nonzero buffer size, and checks Stop/Destroy results.
It never reads sample-time fields unless their validity flags are set. A failed
Start also destroys the previously created IOProc. The test requires 30 valid
callback observations and rejects any invalid observation in that run.

The comparison remains **backend timestamp/property consistency**. The buffer
size is an observed property, not a measured callback frame count. The two-buffer
tolerance is preserved. Silence is rendered, and no external clock, DAC, acoustic
capture or loopback is involved; no physical or round-trip latency is measured.
The zero input-latency assertion applies to the output-only fixture configuration.

`test_object_ids.c` now owns three separate returned UID objects, validates all
three results and sizes, compares default output against event output, and
releases every returned object on success or failure. Its fixed object IDs are
an inherited backend regression, not a general requirement imposed on macOS HAL.

`test_hal_rate_follow.c` now checks device/rate queries and queue operations,
publishes callback completion/error state atomically, and fails when the bounded
run-loop interval ends without a successful drain. `PLAYED` and its final OK
marker appear only after drain and successful disposal. The script requires those
markers and a zero guest exit, checks that its capture process survived until
intentional termination, and rejects a partial PCM sample. The existing tone and
duration thresholds are preserved: less than 20 Hz error around 1 kHz and a
captured signal span strictly between 1.0 and 2.6 seconds for a requested 2-second
tone. This startup-loss tolerance is explicitly not a dropout/continuity guarantee.

The file contains an original tone generator; its command-line test policy is
8–192 kHz and 0.5–60 seconds. `DEVICE_RATE` reports a HAL property. Monitor PCM is
an independent captured signal at the requested recorder rate, but remains inside
the audio server. It does not establish hardware clock rate or physical latency.

## Runner results and fixture ownership

`tests/coreaudio/run-hal-tests.sh` has explicit completion markers for its known
tests. It rejects an unsupported name before touching a fixture, a zero exit
without the correct marker, a nonzero failure exit, and explicit failure records.
The device-list test's plain `PASS` marker is handled separately. A `SKIP` record
or exit 77 is recorded as skipped, not passed. The summary reports all three counts.

| Runner exit | Meaning |
| --- | --- |
| 0 | At least one completed test passed and no test or cleanup failed; summary may contain skips |
| 1 | Test, setup, capture, or cleanup failure |
| 77 | Every selected test was skipped |
| 64 | Selected test has no registered completion-marker policy |

The default selection remains `test_device_uid`, `test_hal_rate`,
`test_hal_transport`, `test_hal_volume` and `test_hal_properties`. Known optional
selections include `test_object_ids`, `test_output_latency`, `test_stream_formats`,
`test_io_race`, `test_auhal` and `test_device_list_notifications`. Rate-follow and
external-change tests use their dedicated host scripts.

The HAL fixture now requires a unique owner token for both operations:

```sh
fixture_owner=$(mktemp -d)
tests/coreaudio/fixture-hal.sh up "$fixture_owner"
# Run only the intended test against the selected private audio service.
tests/coreaudio/fixture-hal.sh down "$fixture_owner"
rmdir "$fixture_owner"
```

The runners supply their own unique token automatically. A host `flock` serializes
fixture metadata operations, and a recorded token prevents another invocation's
cleanup from unloading the active fixture. Runners no longer perform an unowned
pre-run teardown. Failed setup rolls back only modules recorded by its owner;
failed unloads retain only the remaining IDs for that owner to retry. Missing
ownership metadata causes refusal rather than adoption of old state. Host default
changes and restoration are checked in the HAL and rate-follow runners.

Use a private audio-server session and coordinate guest-prefix ownership before
live execution. Fixed device names still require serialization within that audio
session. Tokens do not authenticate a restarted server or make persisted module
IDs safe across server replacement. Do not reuse stale state across such a change.
The older `fixture.sh` null-source helper is unchanged and is not covered by this
owner-token protection. `test_hal_external.sh` uses the ownership guard, but its
older readiness handling and volatile notification counters remain follow-up work.

## Validation matrix

| Lane | Tests / inputs | What it can establish | Prerequisites and limits |
| --- | --- | --- | --- |
| Host implementation | Production registry, PA format helpers, PW timing/lifecycle helpers | Behavior of the actual portable implementation under deterministic tests and sanitizers | Linux host; separate from CoreAudio guest API execution |
| Host shell orchestration | `test_harness.py` | Honest PASS/SKIP/FAIL classification, completion markers, capture-result gating, fixture ownership and rollback | Isolated fake commands and generated PCM; no sound service or guest |
| HAL properties | Default five tests plus `test_stream_formats` | Property values/sizes, range and format consistency, state changes and listener observations | Working guest and private named audio fixtures; inherited immediate-notification assumptions still need review |
| Backend identity | `test_object_ids` | Three fixed backend roles remain distinct and addressable | Implementation regression, not universal HAL object numbering |
| Callback lifecycle | `test_io_race`, `test_output_latency` | Actual callback occurrence, start/stop behavior, self-stop, timestamp/property consistency | Working guest and live audio backend; `test_io_race` still has unchecked operations and volatile synchronization to harden |
| External changes | `test_hal_external`, `test_device_list_notifications` | External property-change propagation and notification behavior | Working guest, isolated host service and checked stimulus timing; skips are distinct |
| Captured digital signal | `test_hal_rate_follow` | Recorded tone frequency and coarse captured duration across queue/device rates | Working guest, audio service, `parec`; no physical latency or sustained-continuity claim |
| Paced AUHAL | `test_auhal` | Frame-count/timestamp/callback and restart observations | Suitably paced sink; its own header warns that null sinks can deliver bursts |
| Audio files | `test_audiofile`, existing PCM fixtures | Serialization, conversion, seeking and sample preservation | Guest frameworks and files; no live server needed; adapt its guest-side shell cleanup before campaign execution |
| Physical audio | Separate controlled loopback/capture workload | Round-trip latency, physical clock behavior, dropouts over a declared duration | Real devices, independent capture/timing evidence and recorded environment; not provided by these tests |

## Reproduce the available checks

Host harness regression command:

```sh
python3 -m unittest discover -s tests/maclinx/coreaudio -p 'test_*.py' -v
bash -n tests/coreaudio/run-hal-tests.sh tests/coreaudio/fixture-hal.sh \
  tests/coreaudio/test_hal_rate_follow.sh tests/coreaudio/test_hal_external.sh
```

The harness uses temporary directories, a fake `pactl`, a fake guest launcher and
generated tone data; the only real process controls exercise those local doubles.
Each script invocation is bounded. These doubles are never linked into CoreAudio
and are not a replacement framework or backend.

Compile each changed C program through the real source SDK, for example:

```sh
clang -target x86_64-apple-macos11.0 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -iframework "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/System/Library/Frameworks/CoreServices.framework/Frameworks" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -fblocks -std=gnu11 -Wall -Wextra -Werror \
  -c tests/coreaudio/test_output_latency.c -o /tmp/test_output_latency.o
```

Repeat for `test_object_ids.c` and `test_hal_rate_follow.c`. The latter requires
AudioToolbox as well as CoreAudio/CoreFoundation when linked. Root's guest manifest
owns compile/link/run integration. The legacy shell runner expects already linked
executables named `<test>_<arch>`; it does not build them.

## Provenance and current evidence

Changes are original test/harness code informed by the inherited tests, public
source-SDK API declarations, C11 synchronization semantics and the previously
reviewed public CoreAudio callback/timestamp contracts. No proprietary program,
restricted implementation, sample asset or binary disassembly was used.

Wave 06 observed 13 passing isolated script regressions and clean strict
x86-64/macOS 11 source-SDK compilation for the three changed C tests. Guest/audio
service behavior remains unexecuted in this lane. Root separately owns production
listener, base-object and backend fixes and their implementation-test evidence.
Root linked the latency and object-ID probes against the identified older public
Darling release dependencies. Rate-follow linking was blocked because that
release fixture does not provide the required `AudioQueueAllocateBuffer` and
`AudioQueueEnqueueBuffer` symbols. This is a specific older-fixture link limitation,
not an executed current-checkout AudioQueue failure.
