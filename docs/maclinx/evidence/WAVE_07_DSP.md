# Wave 07 — six original Audio Unit components and reusable rendering host

## 1. Investigated

Read the Wave 06 gate, the existing AudioComponent/AudioUnit dispatch surface,
public AUv2 factory and selector declarations, rendering/property/parameter/reset
contracts and MusicDevice MIDI entry point. Coordinated manager selector typing
and ownership with the audio engineer. This work uses original sources and
signals, with separate portable numerical, Darwin compile/link and guest runtime
lanes. No Apple or third-party application binary was inspected.

## 2. Discovered

The campaign needed an original workload that exercises real component factories,
public lifecycle, format negotiation, parameters, MIDI and rendering without
depending on a proprietary plugin. Portable DSP execution alone cannot establish
that the AudioUnit framework dispatches those calls correctly. Likewise, copying
PCM into a HAL callback does not prove drain, physical output or realtime AU
execution. The official scheduled-parameter contract describes the pre-render
notification path; this bounded fixture explicitly uses direct preparation before
the next render and does not claim full scheduling conformance.

## 3. Implemented

Six original AUv2 factories share the same portable implementation used by Linux
numerical tests: a monophonic sine instrument, gain, stereo pan, integer-frame
feedback delay, one-pole two-band equalizer and linked stereo static compressor.
They support bounded interleaved stereo float32 PCM, finite rates from 8–192 kHz,
up to 4096 frames per call, 4096 delay frames and 128 queued events. Inputs,
overlaps, geometry, parameter limits and complete event batches are checked before
render state/output mutation. Reset clears history and events while preserving
parameters. Render kernels use fixed storage without allocations or locks.

The real adapters implement public AU selector signatures and the standard plugin
interface. They validate stream formats, buses, properties and parameters; pull
effect input through the caller's render callback; reject changed callback buffer
metadata without dereferencing replacement pointers; and maintain silence flags.
Registration retries missing entries after failure while preserving prior IDs.

A reusable C-facing `MXAUHost` owns actual public AudioComponent instances and
calls AudioUnitInitialize, SetProperty, SetParameter, ScheduleParameters, Render,
Reset and MusicDeviceMIDIEvent. The separate guest executable checks lifecycle,
metadata, invalid inputs, independent numerical vectors and a deterministic
six-component chain. Default behavior writes offline original PCM. Optional
`--play` submits already rendered PCM through the real CoreAudio IOProc API.

## 4. Files modified

All ten owned repository files are under `tests/maclinx/audiounit/`:

- `OriginalDSP.h`, `OriginalDSP.cpp`, `dsp_tests.cpp`, `PCMFile.h`
- `OriginalAU.h`, `OriginalAU.cpp`
- `OriginalAUHost.h`, `OriginalAUHost.cpp`
- `plugin_host.cpp`, `PLUGINS.md`

Root separately owns CMake, manifests and framework link integration. The audio
engineer owns manager production changes, component contracts and README. No
commits or edits outside the assigned source scope were made by this agent.

## 5. Public references and provenance

Algorithms, source, data structures, hand-derived vectors and PCM are original.
The actual repository source-SDK declarations supply ABI types; no substitute
AudioUnit framework or copied external implementation was created. No restricted
source, CoreCrypto, Apple implementation or proprietary asset was used.

- [Apple AudioComponentPlugInInterface](https://developer.apple.com/documentation/audiotoolbox/audiocomponentplugininterface)
- [Apple AudioComponentRegister](https://developer.apple.com/documentation/audiotoolbox/audiocomponentregister(_:_:_:_:).md)
- [Apple AudioUnitSetParameter](https://developer.apple.com/documentation/audiotoolbox/audiounitsetparameter(_:_:_:_:_:_:))
- [Apple AudioUnitScheduleParameters](https://developer.apple.com/documentation/audiotoolbox/audiounitscheduleparameters(_:_:_:).md)
- [Apple AudioUnitRender](https://developer.apple.com/documentation/audiotoolbox/audiounitrender(_:_:_:_:_:_:).md)
- [Apple AudioUnitReset](https://developer.apple.com/documentation/audiotoolbox/audiounitreset(_:_:_:).md)
- [Apple MusicDeviceMIDIEvent](https://developer.apple.com/documentation/audiotoolbox/musicdevicemidievent(_:_:_:_:_:))
- [MIDI Association message summary](https://midi.org/summary-of-midi-1-0-messages)
- [MIDI Association MIDI messages overview](https://midi.org/about-midi-part-3midi-messages)

Public documentation is paraphrased in PLUGINS.md; no documentation prose or
external test fixture is copied into the implementation.

## 6. Architectural decisions

Keep the numerical kernels independent from the public framework, then adapt
them through real AU factories. The host never calls the portable Engine directly.
The same equations feed independent Linux tests and actual plugin processing.
The C linkage interface compiles as Objective-C and keeps setup/ownership outside
rendering so Studio can later reuse it.

An adapter atomic entry guard rejects overlapping/reentrant calls instead of
blocking. Setup registration uses a mutex. The common framework dispatch itself
also uses a registry mutex, so allocation/lock claims are restricted to the
original DSP and adapter-owned render path, not the end-to-end public AU path.
Plugin and host destruction require caller serialization.

Immediate scheduled events apply only to the upcoming explicit render. Unsupported
ramps, render notification registration, out-of-block events and unsupported MIDI
messages return errors. No hardware/GPU/codec behavior or third-party plugin
compatibility is inferred from these fixtures.

## 7. Commands executed

After sourcing `/workspace/scratch/e9123e96c05b/campaign/env.sh`, the native lane
builds `OriginalDSP.cpp` and `dsp_tests.cpp` with GCC 14.2.0, C++17 and
`-Wall -Wextra -Werror -pedantic`. The sanitizer variant adds ASan/UBSan,
`-fno-sanitize-recover=undefined` and frame pointers. Runs use explicit checks,
not assertions that disappear under NDEBUG.

```sh
g++ -std=c++17 -Wall -Wextra -Werror -pedantic \
  tests/maclinx/audiounit/OriginalDSP.cpp \
  tests/maclinx/audiounit/dsp_tests.cpp -lm -o <dsp-tests>
<dsp-tests> --output <portable-originals.f32le>
```

Each of `OriginalDSP.cpp`, `OriginalAU.cpp`, `OriginalAUHost.cpp` and
`plugin_host.cpp` passed actual Clang 19.1.7 source-SDK compilation:

```sh
clang++ -target x86_64-apple-macos11.0 \
  -isysroot Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX.sdk \
  -isystem src/external/libcxx/include -stdlib=libc++ -fblocks -std=c++17 \
  -D__DARWIN_ONLY_UNIX_CONFORMANCE=1 -Wall -Wextra -Werror \
  -Isrc/include -Isrc/frameworks/CoreServices/include -c <source> -o <object>
llvm-readobj --file-header --symbols <original-object>
```

Root linked those four objects using ld64.lld, x86_64/macOS 11, `-lSystem -lc++`
and the actual AudioToolbox/CoreAudio/CoreFoundation frameworks under
`campaign/current-link-root`, without permissive unresolved-symbol flags. Exact
command arrays, return codes and hashes are retained in the JSON reports below.

## 8. Tests passed

Final normal and ASan/UBSan portable runs each pass **105,562 checks**. Cases cover
quarter-cycle sine samples, rational gain/delay/compressor vectors, independent
pan square roots and geometric filter response; state/reset/reinitialization;
stable event order, queue capacity and invalid-batch preservation; MIDI note-on,
matching note-off and zero velocity; finite overflow; exact in-place and rejected
partial overlap; and 32–1024-frame/rate matrix cases at 44.1/48/88.2/96 kHz. A
fail-new guard covers the actual tested Engine.process path. This is original
DSP evidence only.

All four actual Darwin translation units pass `-Werror`; LLVM identifies Mach-O
x86_64 objects. Final object sizes are 16,280, 27,072, 7,312 and 81,360 bytes in
the source order above. A strict Objective-C include/use of OriginalAUHost.h
also passes. Root's final executable link passes, with all four source hashes
matching the frozen sources. Executable SHA256:
`80f482cc32ff84aecfc536403558d4fc790de9ae3dc0aaec4a69542078b7f1f9`.

The original portable PCM has 48,000 stereo frames at 48 kHz, 384,000 bytes,
SHA256 `0aa7058a8f34e484f6959db9ee69527b83115b52f648705963a89de35ed0d99b`.
All samples are finite. Left/right peaks are 0.135088623/0.090263337 and RMS
0.078436825/0.052409811. Root independently wrapped/analyzed this data and
confirmed no nonfinite/out-of-range/full-scale samples. These are file-sample
metrics, not audio device or latency measurements.

Root's integrated Wave 07 gate reports all **25 normal and sanitizer CTests**
passing, alongside the separate 3520-check CoreMIDI lane and complete current
CoreAudio/AudioToolbox/CoreMIDI framework links. Those other owners' results do
not change the scope of this agent's numerical tests.

## 9. Tests failed

No final targeted numerical, sanitizer, strict compile, header check or link
failed. Initial strict compilation caught a tautological uint32 versus SIZE_MAX
comparison in PCMFile.h; it was replaced with overflow-safe multiplication and
division, without suppressing warnings. No test was weakened to obtain a pass.
ASan/UBSan found no defect in executed cases; LeakSanitizer was not enabled.

## 10. Tests not executed

No real guest AU selector, registration failure injection, lifecycle, MIDI,
render-notification scheduling or HAL callback ran. No physical output/capture,
drain, latency, xruns, realtime load, GPU or commercial application was tested.
The guest executable's public-API assertions are compiled and linked but remain
unexecuted. Link inputs include current source frameworks over older public
Darling release lower dependencies; this is not a running matching guest.

## 11. Regressions introduced/resolved

Independent audio-owner review found that call_once would permanently prevent
registration retry after a transient null registration. Setup now retries only
missing entries under its mutex and preserves successful IDs. The same review
confirmed selector signatures, frame bounds, scratch ownership and validation of
the whole event batch before mutation. This retry path has source review and
strict compilation, not runtime fault-injection evidence.

Optional HAL reporting now says `callback_frames_filled`, with explicit
pre-rendered PCM semantics. It does not say playback completed or drained.
Documentation also restricts lock/allocation claims and calls out untested
pre-render notification scheduling. These changes were independently reviewed,
recompiled and included in root's final matching-source link.

## 12. Remaining limitations

This is a modest fixed stereo fixture set, without arbitrary bus layouts,
noninterleaved/int PCM, polyphony, SysEx, parameter ramps, presets, UI, plugin
bundles or third-party discovery. The compressor is a static amplitude curve;
the EQ is a two-band one-pole example. It is not a production mixing suite.
The event queue handles only offsets within the next explicit nonzero render;
zero-frame calls preserve events. No automatic MIDI-clock conversion exists.

The host owns one serialized processing chain and uses reusable scratch. Callers
must not dispose it concurrently. `--play` waits up to five seconds for PCM copy
after start; an external guest deadline must bound earlier calls and teardown.
It stops after copying and establishes no drain. On stop/destroy failure it
preserves callback context until process exit to avoid use-after-free and returns
failure. The runtime effect of these paths remains unverified.

## 13. Dependencies blocking further progress

No source-SDK or current-framework link blocker remains for the original AU
host. Actual public-API execution still needs an operational matching guest.
HAL testing additionally requires a functioning backend and compatible negotiated
stereo float32/48-kHz device. Physical/latency claims need independent capture or
measurement. Neither symbols nor numerical host tests remove those blockers.

## 14. Next-wave assignments

Wave 08 now investigates CoreMedia video/image-format matching and the public
CVPixelBuffer/CVBuffer contracts with original fixtures. Keep CMTime for Wave 09.
Studio can later use OriginalAUHost.h for stereo rendering and explicit sample
offset events; preserve the distinction between offline rendering, public AU
execution and HAL submission when adding that integration.

## 15. How to continue

Sources are frozen after the reviewed corrections. Root owns commits and shared
integration. Final evidence is under
`/workspace/scratch/e9123e96c05b/campaign/wave07-originals/`: `report.json`,
`compile.json`, native/sanitizer logs, Objective-C header check, object metadata
and the original PCM. Root's matching-source link is recorded at
`campaign/wave07-au-host-current/report.json`; independent file analysis is
`campaign/wave07-originals/analysis.json`. Source and artifact hashes are in those
machine-readable reports.

When a guest is available, execute the compiled public host through the bounded
guest runner, retain its actual exit/result text, and compare rendered file data
independently. Keep `--play` opt-in and report callback copy separately from any
later capture/drain measurement. No successful guest result is asserted now.
