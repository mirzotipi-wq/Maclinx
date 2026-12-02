# Known limitations and unexecuted contracts

This file describes demonstrated campaign boundaries. It is not a list of
proprietary application dependencies. The [capability matrix](COMPATIBILITY_MATRIX.md)
and [wave reports](waves/WAVE_01.md) identify the evidence behind each change.

## Guest execution and complete builds

No original guest contract reached execution in the campaign environment.
The default installed guest was absent; the extracted public release launcher
required its normal privileged installation. A bounded attempt using the
current native launcher/loader with an older server failed group setup and
timed out. That experiment is not a current runtime conformance result.

The complete Mach-O configuration needs the repository's full pinned source
and SDK dependencies. Targeted builds can proceed with a subset, but they do
not establish that all frameworks form a coherent installation. Complete
current graphics links against the older fixture fail on newer Darwin
IOSurface service/logging/OpenGL interfaces. Exact failures are preserved in
[Wave08 build evidence](evidence/WAVE_08_BUILD.json). No unresolved-symbol
allowance was used to conceal them.

GitHub's fast Linux lane executes production helper and diagnostic tests. It
does not install or execute Maclinx. The existing full source/DEB workflows
remain separate; use the exact commit/run observations in BUILD_STATUS and
HANDOFF instead of assuming their result from the fast lane.

## Source, ABI and numerical scope

The inventory covers 37 representative subsystems, not every exported symbol.
All ten evidence states are supported; a subsystem may remain partially
implemented while a narrow native helper has behavior evidence. Counts of
assertions and symbol exports are not compatibility percentages.

The vDSP additions cover periodic float/double windows and radix-2 split-complex
float/double FFTs. They do not qualify all real/complex transforms, DFT variants,
matrix operations, convolution/correlation, resampling or SIMD performance.
BLAS, LAPACK and vForce retain generic declaration/implementation scaffolding.
Their public integer widths, C/Fortran complex ABI, dimensions, workspace and
error behavior need explicit typed implementation and independent validation.

CoreMedia rational arithmetic tests execute actual production source, using
declaration-only CF adapters and dead stripping for unused serialization.
They do not test CF dictionaries, clocks/timebases or media scheduling.
Remaining time/range/mapping stubs and malformed/nonnumeric combinations are
explicitly outside the tested subset. Existing historical quirk comments are
preserved; this campaign did not reproduce their claimed macOS observations.

## Foundation and desktop

Foundation/CF collection, scheduling and document probes compile and link, but
their guest assertions remain pending. The zero-limit NSUndoManager defect
identified in inherited Foundation is pinned by a regression but not patched
through an unpublished dependency gitlink. A publishable dependency change is
needed before updating that pin.

Studio exercises actual AppKit/QuartzCore source interfaces. It was not shown
on a display in this environment. Layer model state is not proof of displayed
composition, and bitmap allocation is not proof of correct rendered pixels.
The large timeline draws repeated tiles; it is not thousands of distinct
interactive controls. Broad Auto Layout, text/font fidelity, accessibility,
drag/drop, outline/collection views and split-view coverage remain incomplete.

The host had no DISPLAY/WAYLAND_DISPLAY session, `/dev/dri` or `/dev/snd`.
Graphics prerequisite reporting observes configuration; it does not connect
to a GPU or demonstrate Metal/Vulkan/OpenGL execution.

## Audio and MIDI

CoreAudio listener ownership, PCM geometry and backend state corrections have
native/source/link evidence. No live enumeration, hardware hotplug, full-duplex
capture, sustained output, underrun, scheduling, drift or loopback latency test
ran. A requested frame count or sample rate is a test input, not measured
end-to-end latency. Successful API returns alone cannot establish audible PCM.

PulseAudio remains the default backend and may be served by pipewire-pulse.
Native PipeWire remains experimental and opt-in. Its software progress is not
a hardware-correlated clock. Its self-stop reaper still creates a thread and
requires live lifecycle qualification. The Pulse readiness deadline does not
bound every preceding connection operation. These corrections do not certify
the whole backend as real-time safe.

The original AUv2 host/plugins test lifecycle, selectors, parameters and
rendering contracts. Actual guest AU rendering remains unexecuted. The original
native PCM artifact exercises shared DSP kernels, not AU framework dispatch or
CoreAudio output. AUv3, broad component formats, third-party plugins and plugin
UI behavior are not qualified.

CoreMIDI implements bounded process-local MIDI1 clients, ports and endpoints.
Native router/packet tests run; the real guest probe links. There is no ALSA or
native PipeWire MIDI transport and no interprocess service. Received timestamps
are preserved; future send scheduling is unsupported. A virtual endpoint is not
hardware interoperability.

## AVFoundation extraction

Requested PCM now routes through AVAudioFormat and AudioConverter, but the
original WAV/FLAC guest assertions have not run. Current support is bounded
interleaved output on continuous streams. Discontinuities, edit lists, priming,
gapless metadata, noninterleaved output and channel-layout transformations need
separate work. Resampling/channel mapping rely on the existing converter and
are not numerically qualified by the same-rate fixtures. The inherited demux
interface still conflates some I/O failures with EOF.

Temporary converter callback errors preserve available PCM and allow retry;
the codec decoder/resampler is not incorrectly drained. Source review and
linked regression programs are not execution evidence for that contract.
Inherited FFmpeg deprecation/TODO warnings remain visible in complete target
builds. No broad codec or streaming support claim follows.

## Studio integration

The ten-source original Studio app and genuine engine/project probes compile
and link; the app is packaged, signed and page-signature verified. Their actual
guest assertions have not run. Native mix/copy helper checks and generated PCM
do not establish public AU dispatch, file conversion, AudioQueue behavior or UI
execution.

The app supports render-ahead playback and separately bounded recording, not
full duplex or live MIDI rendering. Its audio engine limits are eight tracks,
1,048,576 stereo frames per buffer, integral 8–192 kHz rates and 64 MiB input
files. Larger model documents remain intact and report an audio limitation.
MIDI note messages affect a later offline render; no physical transport,
future timestamp scheduler or live instrument response is implemented here.

Queue copied-frame counts include up to 3,072 frames of initial priming; they
are neither played frames nor latency measurements. The original AU effects
are invoked at neutral settings in Studio, and the final mix is not limited
or normalized. Imported timeline tiles remain labeled placeholders; the scope
preview alone copies actual rendered or stopped capture data. Media paths are
external references, not embedded project assets. Capture must be exported and
referenced to persist beyond the session.

## Reproducibility and qualification

Local ASan/UBSan checks disable LeakSanitizer because the traced environment
cannot perform its leak-scan prerequisite. CI retains normal leak checking.
i386 numerical sources/ABI compile, but i386 execution was not tested.
Selected current-source executable links embed the actual tested owners and
use identified real lower libraries; they do not create a supported mixed
framework installation.

No Logic Pro application, binary, imports, installer or asset was used.
Nothing in this campaign establishes that Logic Pro launches or operates.
