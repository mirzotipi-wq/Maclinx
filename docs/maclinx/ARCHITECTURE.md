# Maclinx Phase 1 architecture

Maclinx is a fork of Darling. This campaign starts at
`54f6d47bbcee71b7682c62b6492aa1faf10a6960` on the existing default branch,
`master`. It preserves the inherited implementation and its per-component
licenses. The engineering target is general macOS application compatibility
on x86-64 Linux. No dependency requirements of Logic Pro are asserted.

## Execution and framework boundaries

An original Mach-O program enters through the Linux launcher and `mldr`.
The inherited `dyld` handles guest dynamic linking. Darwin system interfaces
in `src/external/xnu/darling/src/libsystem_kernel` communicate with
`darlingserver`. Objective-C, dispatch, libSystem and CoreFoundation form the
foundation for higher frameworks. Host-side helper tests exercise pieces of
this stack; they do not demonstrate execution of a guest application.

Foundation builds on CoreFoundation and the Objective-C runtime. Cocotron
provides the inherited AppKit, CoreGraphics, CoreText, Onyx2D and QuartzCore
implementations. Their existing bootstrap/reexport arrangements should be
preserved. A coarse capability graph is a planning graph, not a replacement
for actual build dependency declarations.

CoreAudio's currently selected default backend is PulseAudio. A host running
PipeWire can serve that interface through pipewire-pulse. The native PipeWire
backend is a separate opt-in implementation with documented limitations in
`cmake/PipeWire.cmake`; neither path has been hardware-qualified by a source
review. The native client boundary in `src/libpipewire` is shared with other
frameworks and must remain reusable.

AudioToolbox owns converters, file services, queues, component management and
Audio Unit dispatch. AudioUnit.framework reexports AudioToolbox; an empty
reexport wrapper is not a missing implementation. AU graphs use public
AudioUnit properties, and instrument MIDI functions must use the existing
component selector dispatch. AVFoundation audio decoding belongs above
AudioToolbox conversion, not in a private duplicate decoder.

CoreMIDI began with generic stub scaffolding. Wave07 added typed MIDI1 packet
ABI and bounded process-local client/port/endpoint routing. Shared registration
owners, a bounded worker queue and disposal draining preserve callback storage
lifetimes. Hardware/interprocess transport is still separate work; virtual
endpoint tests do not establish ALSA or PipeWire device interoperability.

The vDSP subsystem retains independent scalar arithmetic and real FFT code;
Wave09 adds typed complex float/double transforms, periodic windows and public
umbrella exposure with independent numerical oracles. The vForce, BLAS
and LAPACK symbol scaffolding is not evidence of functional numerical APIs.
ELF host math libraries cannot be linked directly into a Mach-O framework;
a future backend needs the established host bridge and correct public ABI.

CoreMedia rational time remains at the media layer, using portable integer
limbs for exact result arithmetic. AVAssetReader's requested PCM path interprets
settings through AVAudioFormat and delegates conversion to AudioConverter.
Neither layer includes a private duplicate of the layer beneath it.

## Evidence and coordination

[`capabilities.json`](../../tools/compatibility/inventory/capabilities.json)
records representative source evidence, dependency IDs, existing tests,
missing tests, priorities and implementation strategy. The ten requested
capability states are supported. Source status and validation context are
separate: Linux host behavior, Mach-O compilation, Mach-O linking, guest
execution and physical measurements must not be conflated.

[`ASSIGNMENTS.json`](ASSIGNMENTS.json) tracks 100 scoped work packages in ten
successive waves. The campaign uses the coordinator and three independent
worker contexts; it does not claim 100 concurrent or separately spawned
agents. Owners edit disjoint paths. Each wave consumes the prior wave's
findings and records its evidence before downstream work is integrated.

Diagnostics live in `tools/compatibility`. They inspect original test files
and captured logs on explicit invocation. They do not instrument production
paths, inspect application instructions, or treat a timeout as proof of a
deadlock. Symbol presence is reported separately from implementation behavior.

## Reference workload

Maclinx Studio Reference Workload is an original API exerciser. Its intended
path is Foundation document services, AppKit controls and drawing, Audio Unit
instrument/effects, CoreMIDI events, AudioToolbox PCM, and CoreAudio output.
It must report each completed or blocked stage explicitly. A Linux-native
DSP test is useful evidence about numerical kernels, but cannot stand in for
the reference application's Maclinx execution.

See [build evidence](BUILD_STATUS.md), [wave reports](waves/WAVE_01.md),
[public sources](PUBLIC_SOURCE_REGISTRY.md), and [handoff](HANDOFF.md).
