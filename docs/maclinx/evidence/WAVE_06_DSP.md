# Wave 06 — experimental native PipeWire contracts and lifetime fixes

## 1. Investigated

Read `docs/maclinx/waves/WAVE_05.md`, the PipeWire HAL implementation, the relevant
base CoreAudio entry points and the shared PipeWire client's public bridge.
Reviewed ASBD conversion, byte/frame properties, per-stream/device counters,
current-time requests, callback buffer handling, pump construction and stop
ownership. Coordinated the internal listener-owner signature with root and the
base/PA owners. No restricted Apple source or application binaries were used.

## 2. Discovered

`getCurrentTime` divided a frame count by sample rate, returning seconds where
the API requires frame time. Every IOProc added to a device counter, multiplying
progress when streams ran concurrently. The method also ignored requested time
representations and returned success for a stopped device.

PWConfig accepted NaN/fractional rates and incompatible sample geometry before a
uint32 conversion. Device frame-range reporting used 64–4096 while inherited
setters and byte-range reporting used 128–2048. Active streams cached an old
rate/layout while setters could report a new one.

Stop joined a pump and invoked listeners with `m_procMutex` held. The base stream
constructor started a thread that could call a derived virtual method before
derived construction finished. The output path accepted replacement pointers
and changed PCM metadata despite the public IOProc contract; it could also queue
audio after a callback stopped itself. The preexisting comment promising silence
on callback errors contradicted Apple's documented unused return status.

## 3. Implemented

- Strict native-endian, interleaved float32 format validation: integral finite
  positive uint32 rate, 1–64 channels, 32 bits, one frame per packet, matching
  frame/packet byte counts, zero reserved field and supported flags only. The
  packed flag may be absent when exact geometry already describes packed data.
- Consistent inclusive 64–4096 frame property policy, byte alignment/overflow
  validation and byte-range reporting. A format change preserves the requested
  frame count and adjusts bytes. Active-stream rate/format/buffer changes fail
  explicitly because live renegotiation is unimplemented. 88.2 kHz joins the
  nominal rate list; invalid current rates are excluded.
- A monotonic maximum of absolute per-stream endpoints replaces additive device
  counting. New streams begin at the current software frontier. Saturating
  arithmetic prevents counter wrap. Only successfully queued output advances
  submission progress; captured frames advance delivered progress.
- Current-time sample fields use frames. Input flags select supported output
  representations, unsupported fields stay invalid, and no active stream yields
  `kAudioHardwareNotRunningError`. The timestamp remains an explicitly documented
  software estimate, without a measured host/hardware clock correlation.
- Complete derived construction precedes pump launch. Launch failure returns an
  inert/failed stream. Requested buffer geometry is snapshotted per stream.
  Wake state uses a pending flag rather than an overflowing event count.
- Registry ownership transfers under lock; joining, deletion and listeners run
  outside it. Self-stop requests shutdown and defers deletion until its callback
  returns. If reaper thread creation fails, the registry retains the stopped
  object for a later external stop instead of destroying a running thread.
- An allocation-free output render helper zeroes the bounded output span before
  the IOProc, ignores the documented unused return status, rejects mutated fixed
  PCM metadata without dereferencing substitute pointers, and submits zero audio
  bytes after self-stop. An invalid layout requests shutdown. Returning a
  dequeued PipeWire buffer with zero bytes only releases that buffer.
- The internal fourth `shared_ptr<void>` listener-owner parameter is forwarded
  to the base registry; the volume notification connection remains intact.

## 4. Files modified

All implementation and test edits are under `src/CoreAudio/CoreAudio/pipewire/`:

- `AudioHardwareImplPW.h` and `AudioHardwareImplPW.cpp`
- `AudioHardwareStreamPW.h` and `AudioHardwareStreamPW.cpp`
- `AudioHardwareStreamPWInput.cpp` and `AudioHardwareStreamPWOutput.cpp`
- `PWConfig.cpp`
- New `PWContracts.h`
- New `tests/PWContractsTest.cpp` and `tests/README.md`

Root separately owns base listener/clock changes and the CMake integration.
No default backend selection, public C ABI, shared libpipewire implementation,
submodule pin or unrelated file was changed by this agent. No commits made.

## 5. Public references and provenance

All code, helper structures, tests and expectations are original. The public
format declarations already in the source SDK supply the actual Core Audio
constants. Host fixtures use synthetic constants and are not fake SDK/ABI types.
No external implementation, proprietary input, restricted source, CoreCrypto
material, instruction inspection or disassembly was used.

- [Apple AudioTimeStamp.mSampleTime](https://developer.apple.com/documentation/coreaudiotypes/audiotimestamp/msampletime.md): frame units.
- [Apple AudioDeviceGetCurrentTime](https://developer.apple.com/documentation/coreaudio/audiodevicegetcurrenttime(_:_:).md): requested/valid representations and stopped-device failure.
- [Apple AudioStreamBasicDescription](https://developer.apple.com/documentation/coreaudiotypes/audiostreambasicdescription.md): rate, frame, packet and stride meanings.
- [Apple AudioDeviceIOProc](https://developer.apple.com/documentation/coreaudio/audiodeviceioproc.md): zeroed output, fixed-PCM metadata preservation and unused return status.
- [Apple AudioHardwareDevice](https://developer.apple.com/documentation/coreaudio/audiohardwaredevice): inclusive frame-size bounds.
- [PipeWire pw_time](https://docs.pipewire.org/structpw__time.html): graph timing, queued data and resampling delays are distinct.
- [PipeWire thread loop](https://docs.pipewire.org/page_thread_loop.html): loop locking and shutdown constraints.
- [PipeWire raw audio parameters](https://docs.pipewire.org/audio_2raw_8h.html): native float formats and the 64-channel position-array bound.

## 6. Architectural decisions

Keep validation/accounting at the native HAL backend. Higher frameworks are not
patched to hide format failures. Private templated helpers compile against the
real public structures in production and ordinary independent field fixtures on
the host. No public symbols are added.

The frame frontier is a bounded correction to existing software accounting,
not a replacement for a measured graph/hardware clock. The already frame-based
math in `AudioHardwareStreamPW::timestamps` was preserved. Live reconfiguration
is rejected rather than claiming the running stream changed. The 64–4096 range
is a backend request policy, not evidence of negotiated quantum or latency.
Malformed callback metadata is rejected before any replacement pointer read.

## 7. Commands executed

From the repository after sourcing `/workspace/scratch/e9123e96c05b/campaign/env.sh`:

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic -pthread \
  src/CoreAudio/CoreAudio/pipewire/tests/PWContractsTest.cpp \
  -o /workspace/scratch/e9123e96c05b/campaign/wave06-pw/pw-contracts
/workspace/scratch/e9123e96c05b/campaign/wave06-pw/pw-contracts
```

The sanitizer variant adds `-g -O1 -fsanitize=address,undefined
-fno-sanitize-recover=undefined -fno-omit-frame-pointer` and runs with
`ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1`.

Each of the five production translation units was compiled with:

```sh
clang++ -target x86_64-apple-macos11.0 \
  -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -isystem src/external/libcxx/include -stdlib=libc++ -fblocks -std=c++17 \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -Wall -Wextra -Werror \
  -Isrc/include -Isrc/frameworks/CoreServices/include -Isrc/libpipewire/include \
  -c <source> -o <object>
llvm-readobj --file-header <object>
```

Exact absolute command arrays, result codes, output, source/artifact hashes and
LLVM metadata logs are in `campaign/wave06-pw/report.json`. Each subprocess had
a 30-second external deadline in the final orchestration run.

## 8. Tests passed

Both normal GCC and ASan/UBSan runs report:

```text
PipeWire portable contracts: 58606 checks passed
```

These checks include 44.1/48/88.2/96 kHz; channels 1–64; every 32–1024 frame size
for four channel layouts; native/opposite endian; missing/unsupported flags;
NaN, infinity, fractional and overflowing rates; frame/packet mismatch; range,
alignment and multiplication boundaries; maximum-counter saturation; concurrent
clock publication; two concurrent stream endpoints and a late stream; requested
time fields and stopped-state rejection; failed ownership preparation and two
concurrent stoppers; a callback reacquiring the registry during shutdown; and
the exact production render/finalize path with self-stop, nonzero status, guard
bytes and deliberately invalid replacement metadata/pointers.

All five actual production translation units pass strict source-SDK compilation
with Clang 19.1.7. LLVM identifies x86_64 Mach-O relocatable objects:

| Source | Object bytes |
| --- | ---: |
| PWConfig.cpp | 54,840 |
| AudioHardwareImplPW.cpp | 131,576 |
| AudioHardwareStreamPW.cpp | 66,104 |
| AudioHardwareStreamPWInput.cpp | 6,168 |
| AudioHardwareStreamPWOutput.cpp | 7,176 |

Root registered `audio_PWContracts`; root reported the integrated 22-entry host
CTest lane passing before the final additional timestamp/output cases. The final
58,606-check runs above were executed independently against the final sources.

## 9. Tests failed

No final targeted test, sanitizer or strict translation-unit compilation failed.
Initial strict compilation found three preexisting unused address constants in
`AudioHardwareImplPW.cpp`; those unused private constants were removed. No
warning was suppressed and no contract assertion weakened. ASan/UBSan reported
no finding for the executed cases; LeakSanitizer was not enabled.

## 10. Tests not executed

No matching guest execution, live PipeWire server negotiation, full HAL pump,
listener dispatch, physical playback/capture, measured latency, real-time load,
xrun recovery or commercial application behavior was executed. The Darwin
objects were compiled, not linked into/executed as a replacement framework.
Host tests use actual portable production helpers; that is not guest ABI or
framework compatibility evidence. No Apple binary was needed.

## 11. Regressions introduced/resolved

Resolved units, additive stream counting, stopped-clock false success, ignored
representation requests, unsafe rate conversion, incoherent float layouts,
property-range mismatch, format reporting during active streams, constructor
thread exposure, joining/listeners under the registry lock and post-self-stop
output submission. Invalid output metadata now stops the stream without reading
callback-substituted memory. Nonzero callback status remains unused in accordance
with the public contract, correcting the prior misleading comment.

Existing correct callback timestamp frame math and the optional native backend
selection are preserved. Root's base `start` now rejects requested times/flags;
PW inherits that implementation and has no timed-start override. Tests use
explicit checks, so defining NDEBUG does not disable them.

## 12. Remaining limitations

Software progress does not account for queue depth, resampler buffering, actual
presentation/capture position, xruns, hardware drift or clock epochs across rate
changes. Delay-based callback timestamps are also estimates. A late stream uses
the current software frontier; this is not physical cross-stream synchronization.
Binary64 cannot retain every integer frame beyond 2^53.

The stream still uses the existing deferred self-stop reaper mechanism, including
thread creation on that path. The new render helper allocates nothing, but this
does not establish an allocation-free entire callback call graph. Full device
destruction with in-flight retirements and server disconnect/reconnect handling
remain unvalidated. A client IOProc that blocks indefinitely can prevent join
completion. Metadata rejection requests stop but leaves registration/ownership
for the caller's normal external stop/destroy lifecycle.

The private client does not expose complete negotiated audio format or queued/
resampler timing information through this bridge. The nominal rate list and
successful requested setters are not hardware capability proof. No real-time
performance or latency bound is established by these host tests.

## 13. Dependencies blocking further progress

No source-SDK compilation blocker remains for the changed PW translation units.
Actual backend behavior needs an operational matching Maclinx guest, a reachable
PipeWire server and controlled virtual/physical devices. Hardware timing claims
require an independent measurement/reference clock. The guest blocker inherited
from Waves 04–05 remains; an older-release link or host helper pass cannot remove
it. Backend selection remains experimental/default OFF.

## 14. Next-wave assignments

Root can consume the completed native helper target and production diff in Wave
07. Further audio work should qualify the exact negotiated layout/quantum,
server disconnect/error transitions, retirements during device teardown, and
graph clock/queue/resampler correlation before making stronger running-time or
latency claims. Preserve a separate portable helper lane, source-SDK object lane
and actual guest/server lane. Original plugin fixtures must not imply validated
plugin hosting merely from compilation or symbol presence.

## 15. How to continue

Review the ten owned source/test files and integrate them with root's listener
owner/base-clock changes. Root handles commits. Rebuild `audio_PWContracts` after
integration and retain the final 58,606-check count and source hashes. When a
matching guest becomes operational, use the established bounded guest runner
and explicitly enable the experimental backend for its own lane. Capture actual
configuration, callback, stop and output evidence; keep genuine failures visible.

Evidence root: `/workspace/scratch/e9123e96c05b/campaign/wave06-pw/`.
`report.json` is the complete final run record; `compile.json` summarizes the five
translation units. Normal/sanitizer execution logs and LLVM file-header logs
are retained alongside the original newly compiled Mach-O objects.
