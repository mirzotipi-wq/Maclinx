# Compatibility matrix

This is a scoped evidence index for 37 representative subsystems. The machine-readable
[inventory](../../tools/compatibility/inventory/capabilities.json) retains source paths,
commands, dependencies, complexity estimates and original test references. It is not
an exhaustive API inventory or a compatibility percentage.

**No guest API assertion or physical audio/display/GPU qualification was completed.**
A Linux-host behavior entry concerns only its named actual helper/kernel. A Mach-O
link entry concerns identified source objects and real lower libraries; it does not
promote an entire framework to runtime support. See [build status](BUILD_STATUS.md)
and the exact wave evidence before interpreting a stage.

## Representative subsystems

| Capability | Source implementation status | Highest recorded stage per context | Next missing evidence |
| --- | --- | --- | --- |
| **runtime.loader** — Darwin runtime: Mach-O loader and universal architecture selection | partially-implemented | Source inspection only | Architecture-specific execution, constructors and real guest loading |
| **runtime.dyld** — dyld: Library loading, symbol binding and initialization | partially-implemented | Source inspection only | Guest library resolution and initializer/TLS runtime tests |
| **runtime.mach** — Darwin runtime: Mach IPC and syscall translation | partially-implemented | Source inspection only | Mach port rights and message delivery through installed runtime |
| **runtime.objc** — Objective-C: Class, category, protocol and autorelease runtime | partially-implemented | Source inspection only | Class/category/protocol/exception/autorelease guest execution |
| **runtime.dispatch** — libdispatch: Queues, synchronization and thread lifecycle | partially-implemented | Source inspection only | Guest workqueue lifecycle and reentrancy |
| **foundation.cf** — CoreFoundation: Collections, resources, preferences and run loops | partially-implemented | Source inspection only | Guest CF ownership, persistence and run-loop behavior |
| **foundation.ns** — Foundation: Collections, Unicode, plist, notifications and undo | partially-implemented | Source inspection only | Foundation guest API and document round trips |
| **graphics.cg** — CoreGraphics: CPU drawing, geometry and text integration | partially-implemented | macho-link: links | Guest bitmap readback and font rendering |
| **graphics.text** — CoreText: Fonts, glyph layout and rasterization | partially-implemented | Source inspection only | Guest font selection, Unicode shaping and pixels |
| **graphics.ca** — QuartzCore: Layer compositing and transactions | partially-implemented | macho-link: links | Layer-backed guest rendering and animation |
| **desktop.appkit** — AppKit: Application, window, view, controls and responder chain | partially-implemented | macho-link: links | Interactive GUI and document behavior through Maclinx |
| **audio.hal** — CoreAudio: Devices, properties, default selection and streams | partially-implemented | macho-link: links | Hardware/server output, disconnect recovery and measured latency |
| **audio.listeners** — CoreAudio: Property listener lifetime and reentrancy | partially-implemented | linux-host: behavior-validated; macho-link: links | Block/function adapter behavior inside a running guest under concurrent delivery/removal; Full device teardown/hotplug lifetime |
| **audio.pulse** — CoreAudio: PulseAudio backend and pipewire-pulse interoperability | partially-implemented | linux-host: behavior-validated; macho-link: links | Actual captured output, full-duplex and device loss |
| **audio.pipewire** — CoreAudio: Native PipeWire backend | partially-implemented | linux-host: behavior-validated; macho-compile: compiles | Native PipeWire device/format/clock and runtime server validation |
| **audio.pcm** — AudioToolbox: PCM conversion and sample-rate conversion | partially-implemented | macho-link: links | Guest converter behavior across rate/format matrix |
| **audio.files** — AudioToolbox: Audio files and extended files | partially-implemented | macho-link: links | File decode/encode round trips and exact frame accounting |
| **audio.queues** — AudioToolbox: Input/output queues and scheduling | partially-implemented | macho-link: links | Execute queue lifecycle/drain/captured-PCM tests in matching guest with sound server |
| **audio.au** — AudioUnit v2: Component discovery, instantiation and render dispatch | partially-implemented | macho-link: links | Execute linked guest lifecycle/render probes; Filesystem plugin discovery and concurrent active-selector disposal qualification; Legacy Carbon Float32 packing and pre-render notification scheduling |
| **audio.musicdevice** — AudioToolbox: MusicDevice MIDI and instrument event dispatch | links | macho-link: links | MIDI-to-instrument-to-PCM guest integration |
| **audio.graph** — AudioUnit v2: Audio processing graph and bus formats | partially-implemented | macho-link: links | Guest graph mixing and render callback errors |
| **midi.services** — CoreMIDI: MIDI 1 clients, ports and virtual endpoints | partially-implemented | linux-host: behavior-validated; macho-link: links | Guest callback/thread and CoreFoundation ownership assertions; Creator-runloop notifications and future-time scheduling; System-wide cross-process service and native hardware transport |
| **midi.linux** — CoreMIDI: Linux hardware MIDI transport | missing | Source inspection only | Actual ALSA/PipeWire MIDI backend and device notifications |
| **graphics.cv** — CoreVideo: CPU pixel buffers, attachments and sharing | partially-implemented | linux-host: behavior-validated; macho-link: links | Guest buffer lifecycle and texture readback |
| **graphics.displaylink** — CoreVideo: Display link lifecycle and callback timing | partially-implemented | macho-link: links | Guest callback timing; physical display timing remains separate |
| **graphics.imageio** — ImageIO: Image codecs, incremental sources and metadata | partially-implemented | Source inspection only | Guest codec round trips and metadata preservation |
| **graphics.ci** — CoreImage: CPU image transforms and render | partially-implemented | Source inspection only | All documented orientations, colorspace and guest rendering |
| **graphics.gl** — OpenGL: Native GL/EGL bridge and swap pacing | partially-implemented | Source inspection only | Guest GL contexts, pixels and presentation |
| **graphics.metal** — Metal: MSL compiler and Vulkan translation | partially-implemented | Source inspection only | Nested build dependencies, device/command/texture guest validation |
| **dsp.vdsp** — Accelerate/vDSP: Arithmetic, reductions, convolution and FFT | partially-implemented | linux-host: behavior-validated; macho-link: links | Guest installed framework ABI/behavior; real-double and other FFT/DFT families; wider vector/convolution/correlation/resampling; performance qualification |
| **dsp.vforce** — Accelerate/vForce: Vector elementary functions | stubbed | Source inspection only | Correct ABI, exceptional float inputs and vector aliasing |
| **dsp.blas** — Accelerate/BLAS: Matrix and vector BLAS APIs | stubbed | Source inspection only | Correct signatures, transpose/leading dimensions and numerical tests |
| **dsp.lapack** — Accelerate/LAPACK: Linear algebra solvers | stubbed | Source inspection only | Workspace, integer/Fortran ABI, singularity and residual tests |
| **media.time** — CoreMedia: Rational time, clocks and timebases | partially-implemented | linux-host: behavior-validated; macho-link: links | Guest clocks/timebases and CF serialization; remaining arithmetic/range stubs; cross-framework scheduling |
| **media.buffers** — CoreMedia: Format descriptions, sample buffers and attachments | partially-implemented | macho-link: links | Attachment and bytes-per-row matching plus guest ownership |
| **media.av** — AVFoundation: Assets, playback and PCM extraction | partially-implemented | macho-link: links | Guest decoded samples, EOF flush, cancellation and exact timestamps |
| **studio.reference** — Maclinx Studio Reference Workload: Original multi-framework integration workload | partially-implemented | linux-host: behavior-validated; macho-link: links | Execute genuine Studio and engine CLI assertions in a coherent matching guest; Displayed GUI/document/media behavior and actual public-AU PCM round trips; AudioQueue callback/drain and captured output with named server/device conditions |

## Meaning of the ten states

| State | Required interpretation |
| --- | --- |
| missing | No implementation identified for the recorded scope. |
| declared-only | A public declaration exists; behavior is absent or unestablished. |
| stubbed | An export/scaffold exists but does not implement the recorded contract. |
| partially-implemented | Source implements a subset; scope and gaps remain explicit. |
| compiles | Named source and target compile with recorded toolchain/headers. |
| links | Named objects resolve against identified real libraries. |
| runtime-tested | Named program actually executes in the specified context. |
| behavior-validated | Contract assertions pass for the specified subset/context. |
| integration-validated | Multiple named parts pass end-to-end assertions in the specified context. |
| performance-qualified | Named measurements include units, conditions and acceptance criteria. |

Implementation status is not automatically replaced by the highest validation stage.
For example, native FFT arithmetic can be behavior-validated while Accelerate as a
whole remains partially implemented. No Logic Pro dependency or runtime claim is
inferred from this inventory.
