# AudioQueue reset public-contract probe

`reset_contracts.c` creates an output queue for mono signed packed 16-bit PCM,
with a null callback run loop, then allocates and enqueues one nonempty buffer.
It never starts the queue or requests playback. During `AudioQueueReset`, the
output callback attempts exactly one re-enqueue of that same valid buffer.
The required result is `kAudioQueueErr_EnqueueDuringReset` (`-66632`). Reset and
synchronous disposal must also succeed. The callback is disarmed before cleanup,
including when an implementation wrongly accepts the re-enqueue.

The fixture targets the existing no-runloop callback path. It does not assert
that every platform or callback delivery arrangement must invoke the callback
synchronously. It accepts the enqueue result only when the complete attempt is
observed inside the reset call's bracket. Shared callback state uses compiler
atomic builtins, including the single-attempt gate. An already admitted callback
has a bounded two-second completion wait; an undrained callback prevents disposal
and keeps its static state alive until process exit. The outer process timeout
also bounds a hung reset or disposal call.

Queue/buffer creation or initial enqueue failure, an absent callback, or a
callback outside the observed reset window produces an explicit `BLOCKED`
diagnostic, a `FAIL` summary with positive failures, and exit 77. These conditions
are missing prerequisites, never passes. A contract mismatch exits 1. Acceptance
requires exit 0 and exactly one JSON summary with `schema_version: 1`,
`probe: audioqueue_reset`, `status: PASS`, a positive integer `checks` value, and
integer `failures: 0`. A timeout or missing summary is not acceptance.
The registered contract also requires the typed boolean `blocked: false`.

`audioqueue-reset` is registered in `tools/compatibility/guest-probes.json` and
links this original fixture against the installed AudioToolbox and CoreFoundation
frameworks. It does not substitute framework implementation sources or test
shims. The generic runner's special blocked-exit contract requires a marker-only
result with no JSON summary; this fixture deliberately retains its `FAIL` JSON
summary and exit 77. Consequently a prerequisite failure is recorded as `failed`
by that runner, with the `BLOCKED` diagnostic and `blocked: true` available in the
captured output. Neither representation can produce runtime acceptance.

## Build and run

On macOS, compile and run this standalone executable:

```sh
clang -std=gnu11 -Wall -Wextra -Werror -fblocks \
  tests/maclinx/audioqueue/reset_contracts.c -framework AudioToolbox \
  -framework CoreFoundation -o /tmp/audioqueue_reset
/tmp/audioqueue_reset
```

From the repository root, check public source-SDK declarations and types:

```sh
source ../env.sh
mkdir -p ../agentwork/a077
clang -target x86_64-apple-macos11.0 \
  -isysroot "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk" \
  -iframework "$PWD/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk/System/Library/Frameworks/CoreServices.framework/Frameworks" \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -std=gnu11 -Wall -Wextra -Werror -fblocks \
  -c tests/maclinx/audioqueue/reset_contracts.c -o ../agentwork/a077/audioqueue_reset.o
```

The registered builder performs the same strict object-only check and records
source hashes and compilation artifacts:

```sh
source ../env.sh
python3 tools/compatibility/guest.py --probe audioqueue-reset \
  --build-dir ../agentwork/a080/audioqueue-reset
python3 -m unittest discover -s tests/maclinx/runtime -p 'test_audioqueue_probe.py' -v
```

The Python tests exercise result admission and manifest wiring only. They reject
zero checks, mistyped or missing fields, malformed or repeated summaries, failed
and blocked fixture results, and unsuccessful or timed-out execution even when
the output contains an otherwise valid success summary. They do not validate
AudioQueue behavior. The four required core runtime probes remain unchanged.

For framework linking and execution, add `--link --run --guest-root <installation>`
and `--runtime-identity <matching-identity.json>` to the builder command. The
runner retains its external process timeout and captures output. A matching
current installation and the real frameworks are required; object compilation
does not satisfy either prerequisite.

For an installed Darling guest, use the guest-testing skill's `guest-cc.sh`
with AudioToolbox and CoreFoundation, then wrap execution in
`timeout -s KILL 15 darling shell /Volumes/SystemRoot/<absolute-host-path>`
with `</dev/null` and output redirected to a file. Do not pipe guest output.
Record the runtime identity, complete output and exit code. Object compilation
alone does not validate callback behavior or confirm a runtime defect.

This probe covers only reset/re-enqueue rejection. It does not validate
asynchronous disposal, listener lifetime or callback reentrant disposal, and
does not justify production lifecycle changes to those separate paths.

## Provenance

Original test, generated zero-valued PCM fixture, and public SDK declarations.
No Apple implementation, restricted source, third-party implementation or binary
inspection was used. Contracts are paraphrased from public Apple documentation:

- [AudioQueueReset](https://developer.apple.com/documentation/audiotoolbox/audioqueuereset(_:)):
  removes scheduled buffers and returns them through callbacks as needed.
- [kAudioQueueErr_EnqueueDuringReset](https://developer.apple.com/documentation/audiotoolbox/kaudioqueueerr_enqueueduringreset):
  enqueue rejection during reset, stop and disposal.
- [Audio Queue Services](https://developer.apple.com/documentation/audiotoolbox/audio-queue-services):
  public queue, allocation, enqueue and disposal interfaces.
